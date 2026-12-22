package app.frameduplicate.android;

import android.accessibilityservice.AccessibilityService;
import android.content.Context;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.Point;
import android.graphics.drawable.GradientDrawable;
import android.hardware.display.DisplayManager;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.util.TypedValue;
import android.view.Display;
import android.view.Gravity;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityEvent;
import android.widget.FrameLayout;
import android.widget.TextView;

/**
 * The window above the game. It belongs to an accessibility service because only such a window may be opaque and still
 * let touches through; from any other app Android blocks them. The service reads nothing: all it hears is which app
 * just opened a window.
 *
 * An accessibility window lies above everything, also above the notification shade and the keyboard. Those are not in
 * the captured picture, so while one is open the window moves out of the screen. Moving keeps its surface alive:
 * coming back takes one frame.
 */
public final class OverlayService extends AccessibilityService {
    interface Host {
        void onSurface(Surface s, int width, int height);

        void onSurfaceGone();

        void onOverlayGone();
    }

    private static final int PANEL_MS = 10000;      // nobody tells us that a panel closed: look again after this
    private static final int SMALL_PANEL_MS = 3500; // volume
    private static final int KEYBOARD_MS = 30000;

    /** Set while the user has the service turned on */
    static OverlayService instance;
    static Runnable changed;

    private final Handler main = new Handler(Looper.getMainLooper());
    private final Point size = new Point();
    private WindowManager windows;
    private DisplayManager displays;
    private Host host;
    private FrameLayout root;
    private TextView label;
    private MarkerView marker;
    private WindowManager.LayoutParams place;
    private boolean wanted;
    private boolean panel;
    private boolean statusBar;
    private boolean keyboard;

    static boolean enabled(Context c) {
        if (instance != null) return true;
        final String on = Settings.Secure.getString(c.getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES);
        return on != null && on.contains(c.getPackageName() + "/");
    }

    @Override
    protected void onServiceConnected() {
        windows = getSystemService(WindowManager.class);
        displays = getSystemService(DisplayManager.class);
        instance = this;
        if (changed != null) changed.run();
    }

    @Override
    public boolean onUnbind(Intent intent) {
        gone();
        return super.onUnbind(intent);
    }

    @Override
    public void onDestroy() {
        gone();
        super.onDestroy();
    }

    private void gone() {
        if (instance != this) return;
        final Host h = host;
        close();
        instance = null;
        if (h != null) h.onOverlayGone();
        if (changed != null) changed.run();
    }

    @Override
    public void onInterrupt() {
    }

    // ---------------------------------------------------------------- panels of the system

    @Override
    public void onAccessibilityEvent(AccessibilityEvent e) {
        if (root == null || e.getEventType() != AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED) return;
        final String app = String.valueOf(e.getPackageName()), kind = String.valueOf(e.getClassName());
        if (app.equals(getPackageName())) return;
        Variant.log("window: " + app + " " + kind);
        final String typing = Settings.Secure.getString(getContentResolver(), Settings.Secure.DEFAULT_INPUT_METHOD);
        if (app.equals("com.android.systemui")) {
            block(kind.toLowerCase(java.util.Locale.ROOT).contains("volume") ? SMALL_PANEL_MS : PANEL_MS);
        } else if (kind.contains("SoftInput") || typing != null && typing.startsWith(app + "/")) {
            block(KEYBOARD_MS);
        } else {
            free.run();
        }
    }

    private void block(int ms) {
        main.removeCallbacks(free);
        main.postDelayed(free, ms);
        panel = true;
        arrange();
    }

    private final Runnable free = new Runnable() {
        @Override
        public void run() {
            main.removeCallbacks(this);
            panel = false;
            arrange();
        }
    };

    private final View.OnApplyWindowInsetsListener insets = new View.OnApplyWindowInsetsListener() {
        @Override
        public WindowInsets onApplyWindowInsets(View v, WindowInsets w) {
            final boolean bar = w.isVisible(WindowInsets.Type.statusBars()), keys = w.isVisible(WindowInsets.Type.ime());
            if (bar != statusBar || keys != keyboard) Variant.log("insets: status bar " + bar + ", keyboard " + keys);
            // A full-screen game got its screen back, or the keyboard closed: the panel is gone
            if (statusBar && !bar || keyboard && !keys) free.run();
            statusBar = bar;
            keyboard = keys;
            arrange();
            return WindowInsets.CONSUMED;
        }
    };

    // ---------------------------------------------------------------- the window

    /** Opens the window, out of sight. `h` gets the surface as soon as there is one. */
    void open(Host h) {
        close();
        host = h;
        wanted = false;
        panel = false;
        keyboard = false;

        final SurfaceView picture = new SurfaceView(this);
        picture.getHolder().setFormat(PixelFormat.RGBX_8888);
        picture.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override
            public void surfaceCreated(SurfaceHolder s) {
            }

            @Override
            public void surfaceChanged(SurfaceHolder s, int format, int width, int height) {
                Variant.log("surface " + width + "x" + height);
                // Without this the display may slow down to the game's own rate
                s.getSurface().setFrameRate(refreshRate(), Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
                if (host != null) host.onSurface(s.getSurface(), width, height);
            }

            @Override
            public void surfaceDestroyed(SurfaceHolder s) {
                if (host != null) host.onSurfaceGone();
            }
        });

        label = new TextView(this);
        label.setTextColor(Color.WHITE);
        label.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        label.setVisibility(View.GONE);
        final GradientDrawable back = new GradientDrawable();
        back.setColor(0x99000000);
        back.setCornerRadius(dp(8));
        label.setBackground(back);
        label.setPadding(dp(8), dp(3), dp(8), dp(3));

        root = new FrameLayout(this);
        root.addView(picture, new FrameLayout.LayoutParams(-1, -1));
        final FrameLayout.LayoutParams at = new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.LEFT);
        at.leftMargin = dp(44);     // clear of rounded corners and most cameras
        at.topMargin = dp(12);
        root.addView(label, at);
        root.setOnApplyWindowInsetsListener(insets);

        measure();
        place = window(size.x, size.y);
        place.x = size.x;
        place.preferredDisplayModeId = fastest().getModeId();
        windows.addView(root, place);
        displays.registerDisplayListener(turned, main);
    }

    void close() {
        main.removeCallbacks(free);
        removeMarker();
        if (root == null) return;
        displays.unregisterDisplayListener(turned);
        host = null;
        final View old = root;
        root = null;
        windows.removeViewImmediate(old);
    }

    private WindowManager.LayoutParams window(int width, int height) {
        final WindowManager.LayoutParams p = new WindowManager.LayoutParams(width, height,
                WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                        | WindowManager.LayoutParams.FLAG_ALT_FOCUSABLE_IM      // so that we hear about the keyboard
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS
                        | WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED,
                PixelFormat.TRANSLUCENT);
        p.gravity = Gravity.TOP | Gravity.LEFT;
        p.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        p.setFitInsetsTypes(0);
        p.windowAnimations = 0;
        p.setTitle("FrameDuplicate");
        return p;
    }

    /** Whether the pictures should be seen. A panel of the system still hides them. */
    void setShown(boolean on) {
        if (wanted == on) return;
        wanted = on;
        arrange();
    }

    boolean isShown() {
        return root != null && wanted && !panel && !keyboard;
    }

    void setLabel(String text) {
        if (label == null) return;
        label.setVisibility(text == null ? View.GONE : View.VISIBLE);
        if (text != null && !text.contentEquals(label.getText())) label.setText(text);
    }

    private void arrange() {
        if (root == null) return;
        final int x = isShown() ? 0 : size.x;
        if (place.x == x && place.width == size.x && place.height == size.y) return;
        place.x = x;
        place.width = size.x;
        place.height = size.y;
        Variant.log("overlay " + (x == 0 ? "shown" : "hidden"));
        windows.updateViewLayout(root, place);
    }

    private final DisplayManager.DisplayListener turned = new DisplayManager.DisplayListener() {
        @Override
        public void onDisplayAdded(int id) {
        }

        @Override
        public void onDisplayRemoved(int id) {
        }

        @Override
        public void onDisplayChanged(int id) {
            if (id != Display.DEFAULT_DISPLAY || root == null) return;
            measure();
            arrange();
        }
    };

    // ---------------------------------------------------------------- the display

    private Display display() {
        return displays.getDisplay(Display.DEFAULT_DISPLAY);
    }

    private void measure() {
        display().getRealSize(size);
    }

    /** Whole display in its current rotation */
    Point displaySize() {
        measure();
        return new Point(size);
    }

    private Display.Mode fastest() {
        final Display.Mode now = display().getMode();
        Display.Mode best = now;
        for (Display.Mode m : display().getSupportedModes()) {
            if (m.getPhysicalWidth() == now.getPhysicalWidth() && m.getPhysicalHeight() == now.getPhysicalHeight()
                    && m.getRefreshRate() > best.getRefreshRate()) best = m;
        }
        return best;
    }

    float refreshRate() {
        return fastest().getRefreshRate();
    }

    private int dp(float v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    // ---------------------------------------------------------------- was the whole screen chosen?

    /** A small blinking pattern on the left edge. It shows up in the capture only when that is the whole screen. */
    void showMarker() {
        removeMarker();
        marker = new MarkerView(this);
        final int s = dp(MarkerView.DP);
        final WindowManager.LayoutParams p = window(s, s);
        measure();
        p.x = 0;
        p.y = (size.y - s) / 2;
        windows.addView(marker, p);
    }

    /** Where the marker is, in parts of the display's width and height: x, y, width, height */
    float[] markerPlace() {
        final float s = dp(MarkerView.DP);
        return new float[]{0, ((size.y - (int) s) / 2) / (float) size.y, s / size.x, s / size.y};
    }

    void removeMarker() {
        if (marker == null) return;
        windows.removeViewImmediate(marker);
        marker = null;
    }
}
