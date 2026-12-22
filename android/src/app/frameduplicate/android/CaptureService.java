package app.frameduplicate.android;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ServiceInfo;
import android.graphics.PixelFormat;
import android.hardware.display.DisplayManager;
import android.hardware.display.VirtualDisplay;
import android.media.Image;
import android.media.ImageReader;
import android.media.projection.MediaProjection;
import android.media.projection.MediaProjectionManager;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.SystemClock;
import android.view.Surface;

import java.nio.ByteBuffer;

/** Runs one session: capture → engine → window above the game. Everything here happens on the main thread. */
public final class CaptureService extends Service implements OverlayService.Host {
    static final String START = "app.frameduplicate.android.START", STOP = "app.frameduplicate.android.STOP";
    static final String CODE = "code", DATA = "data";
    private static final int CHECK_MS = 700;

    interface Watcher {
        void onSession();
    }

    // What the screen of the app shows
    static CaptureService running;
    static Watcher watcher;
    static Text problem;
    static String problemDetail = "";
    float gameFps, shownFps;
    boolean aside;

    private final Handler main = new Handler(Looper.getMainLooper());
    private final Aside asideRule = new Aside();
    private Prefs prefs;
    private OverlayService overlay;
    private MediaProjection projection;
    private VirtualDisplay screen;
    private ImageReader probe;
    private FrameEngine engine;
    private Surface output, input;
    private int width, height;              // of the display, the overlay and the capture
    private int contentWidth, contentHeight;    // of the captured app, 0 = not told yet
    private boolean checked;                // it is one app, not the whole screen
    private boolean gameVisible = true;
    private boolean screenOff;
    private boolean live;                   // the engine is drawing pictures
    private long quietSince;

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null && START.equals(intent.getAction()) && running == null) {
            begin(intent);
        } else if (running == null || intent != null && STOP.equals(intent.getAction())) {
            end(null, "");
        }
        return START_NOT_STICKY;
    }

    private void begin(Intent intent) {
        running = this;
        problem = null;
        problemDetail = "";
        prefs = new Prefs(this);
        final Intent data = intent.getParcelableExtra(DATA, Intent.class);
        final OverlayService above = OverlayService.instance;
        try {
            startForeground(1, note(), ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION);
            if (data != null) projection = getSystemService(MediaProjectionManager.class).getMediaProjection(intent.getIntExtra(CODE, 0), data);
        } catch (RuntimeException e) {      // the permission is good for one session only
            Variant.log("projection: " + e);
        }
        if (projection == null || above == null) {
            end(projection == null ? Text.CAPTURE_FAILED : Text.NEEDS_OVERLAY, "");
            return;
        }
        overlay = above;
        projection.registerCallback(events, main);
        registerReceiver(screenEvents, screenFilter());
        overlay.open(this);
        tell();
    }

    private Notification note() {
        final boolean tr = prefs.turkish();
        final NotificationManager m = getSystemService(NotificationManager.class);
        m.createNotificationChannel(new NotificationChannel("running", Text.CHANNEL.in(tr), NotificationManager.IMPORTANCE_LOW));
        final PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class), PendingIntent.FLAG_IMMUTABLE);
        final PendingIntent stop = PendingIntent.getService(this, 1, new Intent(this, CaptureService.class).setAction(STOP), PendingIntent.FLAG_IMMUTABLE);
        return new Notification.Builder(this, "running")
                .setSmallIcon(R.drawable.status)
                .setContentTitle("FrameDuplicate")
                .setContentText(Text.NOTE.in(tr))
                .setContentIntent(open)
                .setOngoing(true)
                .setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE)
                .addAction(new Notification.Action.Builder(null, Text.STOP.in(tr), stop).build())
                .build();
    }

    /** Stops everything. `why` = null when the user wanted it. */
    void end(Text why, String detail) {
        Variant.log("end " + why + " " + detail);
        if (running == this) {
            running = null;
            if (why != null) {
                problem = why;
                problemDetail = detail;
            }
        }
        main.removeCallbacksAndMessages(null);
        if (overlay != null) {
            overlay.close();
            overlay = null;
            unregisterReceiver(screenEvents);
        }
        if (engine != null) engine.stop();
        engine = null;
        if (screen != null) screen.release();
        screen = null;
        if (probe != null) probe.close();
        probe = null;
        if (projection != null) {
            projection.unregisterCallback(events);
            projection.stop();
        }
        projection = null;
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
        tell();
    }

    @Override
    public void onDestroy() {
        if (running == this) end(null, "");
        super.onDestroy();
    }

    private static void tell() {
        if (watcher != null) watcher.onSession();
    }

    /** Changed in the app while running */
    void applySettings() {
        if (engine != null) {
            engine.setMode(prefs.multiplier(), prefs.halfRate());
            applyPicture(engine);
        }
        if (!prefs.showFps() && overlay != null) overlay.setLabel(null);
    }

    private void applyPicture(FrameEngine e) {
        final int[] v = prefs.picture();
        Variant.log("picture " + v[0] + " " + v[1] + " " + v[2] + " " + v[3]);
        e.setPicture(v[0], v[1], v[2], v[3]);
    }

    // ---------------------------------------------------------------- the overlay

    @Override
    public void onSurface(Surface s, int w, int h) {
        final boolean first = output == null && screen == null;
        output = s;
        width = w;
        height = h;
        live = false;
        show();
        if (first) {
            check();
        } else if (engine != null) {
            engine.resize(s, w, h);
            if (screen != null && input != null) screen.resize(w, h, density());
        } else if (checked) {
            startEngine();
        }
    }

    @Override
    public void onSurfaceGone() {
        output = null;
        live = false;
        show();
        // Android takes the surface away only when the window goes: a new one starts a new engine
        if (engine != null) engine.stop();
        engine = null;
        input = null;
    }

    @Override
    public void onOverlayGone() {
        end(Text.OVERLAY_GONE, "");
    }

    private int density() {
        return getResources().getConfiguration().densityDpi;
    }

    // ---------------------------------------------------------------- one app or the whole screen?

    /**
     * Android lets the user choose the whole screen too and does not tell us. Our own pictures would then be captured
     * again and again. So first show a small pattern above everything and look for it in a small capture.
     */
    private void check() {
        final int w = Math.max(width / 2, 1), h = Math.max(height / 2, 1);
        probe = ImageReader.newInstance(w, h, PixelFormat.RGBA_8888, 3);
        overlay.showMarker();
        final float[] at = overlay.markerPlace();
        probe.setOnImageAvailableListener(new ImageReader.OnImageAvailableListener() {
            @Override
            public void onImageAvailable(ImageReader r) {
                try (Image i = r.acquireLatestImage()) {
                    if (i != null && !checked && hasMarker(i, at)) main.post(wholeScreen);
                } catch (RuntimeException e) {
                    Variant.log("probe: " + e);
                }
            }
        }, main);
        try {
            screen = projection.createVirtualDisplay("FrameDuplicate", w, h, density(),
                    DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR, probe.getSurface(), null, null);
        } catch (RuntimeException e) {
            Variant.log("virtual display: " + e);
            screen = null;
        }
        if (screen == null) {
            end(Text.CAPTURE_FAILED, "");
            return;
        }
        main.postDelayed(oneApp, CHECK_MS);
    }

    private final Runnable wholeScreen = new Runnable() {
        @Override
        public void run() {
            if (running == CaptureService.this && !checked) end(Text.WHOLE_SCREEN, "");
        }
    };

    private final Runnable oneApp = new Runnable() {
        @Override
        public void run() {
            if (overlay == null) return;
            checked = true;
            overlay.removeMarker();
            startEngine();
        }
    };

    private static boolean hasMarker(Image image, float[] at) {
        final Image.Plane p = image.getPlanes()[0];
        final ByteBuffer b = p.getBuffer();
        final int[] rgb = new int[4];
        for (int k = 0; k < 4; ++k) {
            final int x = (int) (image.getWidth() * (at[0] + at[2] * (0.25f + 0.5f * (k % 2))));
            final int y = (int) (image.getHeight() * (at[1] + at[3] * (0.25f + 0.5f * (k / 2))));
            final int o = y * p.getRowStride() + x * p.getPixelStride();
            if (o < 0 || o + 2 >= b.limit()) return false;
            rgb[k] = (b.get(o) & 255) << 16 | (b.get(o + 1) & 255) << 8 | b.get(o + 2) & 255;
        }
        return MarkerView.matches(rgb);
    }

    // ---------------------------------------------------------------- the engine

    private void startEngine() {
        if (output == null || engine != null || projection == null) return;
        final FrameEngine[] self = new FrameEngine[1];
        // The engine calls from its own thread, and answers of a stopped engine may still be on their way
        final FrameEngine e = new FrameEngine(getAssets(), new FrameEngine.Listener() {
            @Override
            public void onReady(final Surface capture) {
                main.post(new Runnable() {
                    @Override
                    public void run() {
                        if (engine != self[0]) return;
                        input = capture;
                        screen.resize(width, height, density());
                        screen.setSurface(capture);
                        if (probe != null) probe.close();
                        probe = null;
                    }
                });
            }

            @Override
            public void onStats(final float game, final float shown, int analysisHeight) {
                Variant.log("fps " + Math.round(game) + " -> " + Math.round(shown) + " analysis " + analysisHeight);
                main.post(new Runnable() {
                    @Override
                    public void run() {
                        if (engine == self[0]) stats(game, shown);
                    }
                });
            }

            @Override
            public void onError(final String text) {
                main.post(new Runnable() {
                    @Override
                    public void run() {
                        if (engine == self[0]) end(Text.ENGINE, text);
                    }
                });
            }
        });
        self[0] = e;
        engine = e;
        applyPicture(e);
        e.start(output, width, height, overlay.refreshRate(), prefs.multiplier(), prefs.halfRate());
    }

    private void stats(float game, float shown) {
        final long now = SystemClock.uptimeMillis();
        // A still picture (a menu) needs nothing new. Frames that come in but do not go out: get out of the way.
        if (shown > 0) {
            live = true;
            quietSince = 0;
        } else if (game >= 5 && live) {
            if (quietSince == 0) quietSince = now;
            else if (now - quietSince > 900) live = false;
        }
        aside = asideRule.update(prefs.multiplier() == 0 && !prefs.enhances(), game, overlay.refreshRate(), now);
        show();
        gameFps = game;
        shownFps = overlay.isShown() ? shown : game;
        overlay.setLabel(prefs.showFps() ? Math.round(gameFps) + " → " + Math.round(shownFps) + " FPS" : null);
        tell();
    }

    // ---------------------------------------------------------------- when to be seen

    private void show() {
        if (overlay == null) return;
        // In split screen the game is somewhere on the display, and nobody tells us where
        final boolean full = contentWidth == 0 || Math.abs(contentWidth - width) * 50 <= width && Math.abs(contentHeight - height) * 50 <= height;
        overlay.setShown(checked && output != null && live && full && gameVisible && !screenOff && !aside);
    }

    private final MediaProjection.Callback events = new MediaProjection.Callback() {
        @Override
        public void onStop() {
            end(null, "");
        }

        @Override
        public void onCapturedContentResize(int w, int h) {
            Variant.log("content " + w + "x" + h);
            contentWidth = w;
            contentHeight = h;
            show();
        }

        @Override
        public void onCapturedContentVisibilityChanged(boolean visible) {
            Variant.log("content visible " + visible);
            gameVisible = visible;
            show();
        }
    };

    private static IntentFilter screenFilter() {
        final IntentFilter f = new IntentFilter(Intent.ACTION_SCREEN_OFF);
        f.addAction(Intent.ACTION_SCREEN_ON);
        f.addAction(Intent.ACTION_USER_PRESENT);
        return f;
    }

    private final BroadcastReceiver screenEvents = new BroadcastReceiver() {
        @Override
        public void onReceive(Context c, Intent i) {
            if (Intent.ACTION_SCREEN_OFF.equals(i.getAction())) screenOff = true;
            else if (Intent.ACTION_USER_PRESENT.equals(i.getAction())
                    || !getSystemService(android.app.KeyguardManager.class).isKeyguardLocked()) screenOff = false;
            show();
        }
    };
}
