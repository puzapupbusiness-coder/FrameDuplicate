package app.frameduplicate.android;

import android.content.res.AssetManager;
import android.graphics.SurfaceTexture;
import android.opengl.EGL14;
import android.opengl.EGLConfig;
import android.opengl.EGLContext;
import android.opengl.EGLDisplay;
import android.opengl.EGLExt;
import android.opengl.EGLSurface;
import android.opengl.GLES11Ext;
import android.opengl.GLES31;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Process;
import android.view.Choreographer;
import android.view.Surface;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Arrays;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/**
 * Takes pictures from a capture surface and shows them, with extra ones in between, on an output surface.
 *
 * All work happens on one thread that owns the OpenGL context. The capture surface stays the same from start() to
 * stop(); after resize() only its buffer size changes, so a VirtualDisplay needs resize() but no new surface.
 * resize() returns once the old output surface is no longer in use, so surfaceDestroyed() can call resize(null, w, h).
 * Listener methods run on that thread and must not wait for the thread that calls start, resize or stop.
 */
final class FrameEngine {
    interface Listener {
        void onReady(Surface capture);

        void onStats(float gameFps, float shownFps, int analysisHeight);

        void onError(String text);
    }

    private static final int EGL_OPENGL_ES3_BIT = 0x40;
    private static final int EGL_RECORDABLE = 0x3142;

    private final AssetManager assets;
    private final Listener listener;
    private HandlerThread thread;
    private Handler handler;

    // Only touched on the GL thread
    private EGLDisplay display = EGL14.EGL_NO_DISPLAY;
    private EGLContext context = EGL14.EGL_NO_CONTEXT;
    private EGLConfig config;
    private EGLSurface idle = EGL14.EGL_NO_SURFACE;      // keeps the context alive while there is no output
    private EGLSurface window = EGL14.EGL_NO_SURFACE;
    private GlPipeline pipeline;
    private GlProgram copy;
    private int capturedTexture;
    private SurfaceTexture texture;
    private Surface capture;
    private final float[] matrix = new float[16];
    private int width, height;
    private int multiplier;
    private boolean halfRate;
    private final int[] look = new int[4];               // guarded by this
    private boolean broken;
    private boolean polling;
    private double refresh = 1.0 / 60;
    private final double[] gaps = new double[15];
    private int gapCount;
    private long lastRefresh;
    private long statsTime;
    private int checks;

    FrameEngine(AssetManager assets, Listener l) {
        this.assets = assets;
        this.listener = l;
    }

    // ---------------------------------------------------------------- called from outside

    synchronized void start(final Surface output, final int w, final int h, final float displayHz, final int mult, final boolean half) {
        if (thread != null) return;
        thread = new HandlerThread("FrameEngine", Process.THREAD_PRIORITY_URGENT_DISPLAY);
        thread.start();
        handler = new Handler(thread.getLooper());
        handler.post(guard(new Work() { @Override public void run() throws Exception {
            multiplier = mult;
            halfRate = half;
            refresh = 1.0 / (displayHz >= 20 && displayHz <= 500 ? displayHz : 60);
            openContext();
            pipeline = new GlPipeline(new GlPipeline.Shaders() { @Override public String read(String name) { return FrameEngine.this.read(name); } });
            copy = GlProgram.draw("copy", "#version 310 es\n" + read("full.vert.glsl"), "#version 310 es\n" + read("copy.frag.glsl"));
            pipeline.setOff(mult == 1);
            applyPicture();
            openCapture();
            setOutput(output, w, h);
            statsTime = System.nanoTime();
            Choreographer.getInstance().postFrameCallback(onRefresh);
            listener.onReady(capture);
        }}));
    }

    /** New output or new size. `output` may be null: the engine then waits for the next call. */
    void resize(final Surface output, final int w, final int h) { runAndWait(guard(new Work() { @Override public void run() throws Exception { setOutput(output, w, h); }})); }

    synchronized void setMode(final int mult, final boolean half) {
        if (handler != null) handler.post(new Runnable() { @Override public void run() {
            multiplier = mult;
            halfRate = half;
            if (pipeline != null) pipeline.setOff(mult == 1);
        }});
    }

    /** Sharpening, vibrance, contrast, brighter dark areas: 0..100 each. Any time, also before start(). */
    synchronized void setPicture(int sharpness, int vibrance, int contrast, int shadows) {
        look[0] = sharpness;
        look[1] = vibrance;
        look[2] = contrast;
        look[3] = shadows;
        if (handler != null) handler.post(guard(new Work() { @Override public void run() throws Exception { applyPicture(); }}));
    }

    private void applyPicture() {
        if (pipeline == null) return;
        int[] v;
        synchronized (this) { v = look.clone(); }
        pipeline.setPicture(v[0] / 100f, v[1] / 100f, v[2] / 100f, v[3] / 100f);
    }

    void stop() {
        HandlerThread t;
        Handler h;
        synchronized (this) {
            t = thread;
            h = handler;
            thread = null;
            handler = null;
        }
        if (t == null) return;
        h.post(new Runnable() { @Override public void run() { close(); }});
        t.quitSafely();
        if (Thread.currentThread() == t) return;
        try {
            t.join(3000);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    private void runAndWait(final Runnable r) {
        Handler h;
        synchronized (this) { h = handler; }
        if (h == null) return;
        if (Thread.currentThread() == h.getLooper().getThread()) {
            r.run();
            return;
        }
        final CountDownLatch done = new CountDownLatch(1);
        if (!h.post(new Runnable() { @Override public void run() {
            r.run();
            done.countDown();
        }})) return;
        try {
            done.await(2, TimeUnit.SECONDS);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    /** Any failure stops the work and is reported once */
    private Runnable guard(final Work w) {
        return new Runnable() { @Override public void run() {
            if (broken) return;
            try {
                w.run();
            } catch (Exception e) {
                broken = true;
                listener.onError(e.getMessage() == null ? e.toString() : e.getMessage());
            }
        }};
    }

    private interface Work { void run() throws Exception; }

    // ---------------------------------------------------------------- setting up

    private String read(String name) {
        try (InputStream in = assets.open(name)) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] b = new byte[8192];
            for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
            return out.toString("UTF-8");
        } catch (IOException e) {
            throw new GlProgram.Failure("Missing file " + name);
        }
    }

    private static GlProgram.Failure egl(String what) {
        return new GlProgram.Failure(what + " (EGL error 0x" + Integer.toHexString(EGL14.eglGetError()) + ")");
    }

    private void openContext() {
        display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
        int[] v = new int[2];
        if (display == EGL14.EGL_NO_DISPLAY || !EGL14.eglInitialize(display, v, 0, v, 1)) throw egl("No graphics display");
        EGLConfig[] found = new EGLConfig[1];
        int[] n = new int[1];
        for (int recordable = 1; recordable >= 0 && n[0] == 0; recordable--) {
            int[] want = {EGL14.EGL_RED_SIZE, 8, EGL14.EGL_GREEN_SIZE, 8, EGL14.EGL_BLUE_SIZE, 8, EGL14.EGL_ALPHA_SIZE, 8,
                    EGL14.EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL14.EGL_SURFACE_TYPE, EGL14.EGL_WINDOW_BIT | EGL14.EGL_PBUFFER_BIT,
                    recordable == 1 ? EGL_RECORDABLE : EGL14.EGL_NONE, recordable == 1 ? 1 : EGL14.EGL_NONE, EGL14.EGL_NONE};
            EGL14.eglChooseConfig(display, want, 0, found, 0, 1, n, 0);
        }
        if (n[0] == 0) throw egl("No suitable graphics mode");
        config = found[0];
        context = EGL14.eglCreateContext(display, config, EGL14.EGL_NO_CONTEXT, new int[] {EGL14.EGL_CONTEXT_CLIENT_VERSION, 3, EGL14.EGL_NONE}, 0);
        if (context == EGL14.EGL_NO_CONTEXT) throw egl("OpenGL ES 3 is not available");
        idle = EGL14.eglCreatePbufferSurface(display, config, new int[] {EGL14.EGL_WIDTH, 1, EGL14.EGL_HEIGHT, 1, EGL14.EGL_NONE}, 0);
        if (idle == EGL14.EGL_NO_SURFACE || !EGL14.eglMakeCurrent(display, idle, idle, context)) throw egl("Could not start OpenGL");
        GLES31.glGetIntegerv(GLES31.GL_MAJOR_VERSION, v, 0);
        GLES31.glGetIntegerv(GLES31.GL_MINOR_VERSION, v, 1);
        if (v[0] * 10 + v[1] < 31) throw new GlProgram.Failure("This phone has OpenGL ES " + v[0] + "." + v[1] + ", 3.1 is needed");
    }

    private void openCapture() {
        int[] id = new int[1];
        GLES31.glGenTextures(1, id, 0);
        capturedTexture = id[0];
        texture = new SurfaceTexture(capturedTexture);
        GLES31.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, capturedTexture);
        GLES31.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES31.GL_TEXTURE_MIN_FILTER, GLES31.GL_LINEAR);
        GLES31.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES31.GL_TEXTURE_MAG_FILTER, GLES31.GL_LINEAR);
        GLES31.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES31.GL_TEXTURE_WRAP_S, GLES31.GL_CLAMP_TO_EDGE);
        GLES31.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES31.GL_TEXTURE_WRAP_T, GLES31.GL_CLAMP_TO_EDGE);
        final Runnable taking = guard(new Work() { @Override public void run() throws Exception { take(); }});
        texture.setOnFrameAvailableListener(new SurfaceTexture.OnFrameAvailableListener() {
            @Override public void onFrameAvailable(SurfaceTexture t) { taking.run(); }
        }, handlerOf());
        capture = new Surface(texture);
    }

    private static Handler handlerOf() { return new Handler(android.os.Looper.myLooper()); }

    private void setOutput(Surface output, int w, int h) {
        EGL14.eglMakeCurrent(display, idle, idle, context);
        if (window != EGL14.EGL_NO_SURFACE) EGL14.eglDestroySurface(display, window);
        window = EGL14.EGL_NO_SURFACE;
        if (w > 0 && h > 0 && (w != width || h != height)) {
            width = w;
            height = h;
            texture.setDefaultBufferSize(w, h);
            pipeline.setSize(w, h);
        }
        if (output == null || !output.isValid()) return;
        window = EGL14.eglCreateWindowSurface(display, config, output, new int[] {EGL14.EGL_NONE}, 0);
        if (window == EGL14.EGL_NO_SURFACE || !EGL14.eglMakeCurrent(display, window, window, context)) throw egl("Could not draw over the game");
        EGL14.eglSwapInterval(display, 1);
        pipeline.redraw();
    }

    // ---------------------------------------------------------------- running

    /** A new picture from the system. It is always fetched: otherwise the capture stops. */
    private void take() {
        if (texture == null) return;
        texture.updateTexImage();
        if (width == 0 || !pipeline.canTake()) return;
        texture.getTransformMatrix(matrix);
        long now = System.nanoTime(), time = texture.getTimestamp();
        if (time <= 0 || Math.abs(now - time) > 1000000000L) time = now;      // another clock
        pipeline.beginFrame();
        GLES31.glActiveTexture(GLES31.GL_TEXTURE0);
        GLES31.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, capturedTexture);
        copy.use().matrix("matrix", matrix).set("size", (float) width, (float) height);
        pipeline.drawTriangle();
        GLES31.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, 0);
        pipeline.endFrame(time * 1e-9);
        poll();
        // The first pictures, then now and then: asking after every step would slow some phones down
        if (checks++ < 20 || checks % 300 == 0) pipeline.check("analysis");
    }

    /** Between two refreshes the GPU is asked every two milliseconds whether it is done */
    private void poll() {
        pipeline.poll(System.nanoTime() * 1e-9, false);
        if (polling || !pipeline.busy()) return;
        polling = true;
        handlerOf().postDelayed(guard(new Work() { @Override public void run() throws Exception {
            polling = false;
            if (pipeline != null) poll();
        }}), 2);
    }

    private final Choreographer.FrameCallback onRefresh = new Choreographer.FrameCallback() {
        @Override
        public void doFrame(final long time) {
            if (broken || pipeline == null) return;
            Choreographer.getInstance().postFrameCallback(this);
            guard(new Work() { @Override public void run() throws Exception { refreshed(time); }}).run();
        }
    };

    private void refreshed(long time) {
        measure(time);
        if (window != EGL14.EGL_NO_SURFACE) show(time);
        pipeline.poll(System.nanoTime() * 1e-9, true);
        poll();
        long now = System.nanoTime();
        if (now - statsTime >= 500000000L) {
            double dt = (now - statsTime) * 1e-9;
            statsTime = now;
            int[] c = pipeline.takeCounts();
            listener.onStats((float) (c[0] / dt), (float) (c[1] / dt), pipeline.analysisHeight());
        }
    }

    /** Phones change their refresh rate on the go: the middle one of the last gaps counts */
    private void measure(long time) {
        double gap = (time - lastRefresh) * 1e-9;
        lastRefresh = time;
        if (gap < 0.002 || gap > 0.05) return;
        gaps[gapCount++ % gaps.length] = gap;
        if (gapCount < gaps.length) return;
        double[] x = gaps.clone();
        Arrays.sort(x);
        refresh = x[x.length / 2];
    }

    private void show(long time) {
        int[] v = new int[2];
        EGL14.eglQuerySurface(display, window, EGL14.EGL_WIDTH, v, 0);
        EGL14.eglQuerySurface(display, window, EGL14.EGL_HEIGHT, v, 1);
        if (v[0] <= 0 || v[1] <= 0) return;
        GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, 0);
        // The picture made now is seen two refreshes later
        double target = time * 1e-9 + 2 * refresh;
        if (!pipeline.draw(target, refresh, multiplier, halfRate, v[0], v[1])) return;
        // A little early, so that rounding never moves it to the refresh after
        EGLExt.eglPresentationTimeANDROID(display, window, (long) ((target - 0.4 * refresh) * 1e9));
        boolean ok = EGL14.eglSwapBuffers(display, window);
        pipeline.drawn(ok);
        if (ok) return;
        int e = EGL14.eglGetError();
        if (e == EGL14.EGL_CONTEXT_LOST) throw new GlProgram.Failure("The graphics driver was restarted");
        // The surface is gone: wait for resize()
        EGL14.eglMakeCurrent(display, idle, idle, context);
        EGL14.eglDestroySurface(display, window);
        window = EGL14.EGL_NO_SURFACE;
    }

    private void close() {
        broken = true;
        Choreographer.getInstance().removeFrameCallback(onRefresh);
        if (capture != null) capture.release();
        if (texture != null) {
            texture.setOnFrameAvailableListener(null);
            texture.release();
        }
        texture = null;
        capture = null;
        if (display == EGL14.EGL_NO_DISPLAY) return;
        if (context != EGL14.EGL_NO_CONTEXT && idle != EGL14.EGL_NO_SURFACE) {
            EGL14.eglMakeCurrent(display, idle, idle, context);
            if (copy != null) copy.delete();
            if (pipeline != null) pipeline.delete();
        }
        pipeline = null;
        EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT);
        if (window != EGL14.EGL_NO_SURFACE) EGL14.eglDestroySurface(display, window);
        if (idle != EGL14.EGL_NO_SURFACE) EGL14.eglDestroySurface(display, idle);
        if (context != EGL14.EGL_NO_CONTEXT) EGL14.eglDestroyContext(display, context);
        EGL14.eglReleaseThread();
        window = EGL14.EGL_NO_SURFACE;
        idle = EGL14.EGL_NO_SURFACE;
        context = EGL14.EGL_NO_CONTEXT;
        display = EGL14.EGL_NO_DISPLAY;
    }
}
