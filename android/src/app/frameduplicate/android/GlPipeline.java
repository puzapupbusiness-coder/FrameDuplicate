package app.frameduplicate.android;

import android.opengl.GLES31;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashMap;

/**
 * Everything on the GPU: finds the motion between two pictures and draws the moments in between.
 * A port of mac/Sources/Pipeline.swift. All calls come from the one thread that owns the OpenGL context. Times are
 * seconds on the System.nanoTime() clock.
 *
 * beginFrame, draw the picture into it, endFrame -> poll (often) -> draw (each refresh)
 *
 * A phone shows up to 120 pictures a second and its GPU works through our orders one after the other. A whole
 * analysis in one go would hold up the next picture, so it is cut into slices and one is handed over per refresh.
 */
final class GlPipeline {
    interface Shaders { String read(String name); }

    static final int[] HEIGHTS = {216, 288, 360, 432, 540};      // shorter side of the analysis picture
    private static final int FIRST_STEP = 2;
    private static final double LONGEST = 0.25;                  // a longer pause between two pictures is not filled
    private static final int TIME_ELAPSED = 0x88BF;              // EXT_disjoint_timer_query
    private static final int GPU_DISJOINT = 0x8FBB;

    // Fixed screen elements: the defaults of mac/Sources/Profiles.swift
    private static final float TOLERANCE = 1.5f / 255, HOLD_DIFF = 0.2f, EDGE_RATE = 0.15f, PIN_EDGE = 0.6f, SINGLE_COST = 1.3f;
    private static final int FRAMES = 5, ESTABLISHED = 32, HOLD_DECAY = 4, CAP = 96;
    private static final float CELL = 2;

    private static final class Sizes {
        final int[] w, h;
        final int n;

        Sizes(int outW, int outH, int analysis) {
            double scale = Math.max(1.0, Math.min(outW, outH) / (double) analysis);
            int[] lw = new int[7], lh = new int[7];
            lw[0] = (int) Math.max(1, Math.round(outW / scale));
            lh[0] = (int) Math.max(1, Math.round(outH / scale));
            int c = 1;
            while (c < 7 && (Math.min(lw[c - 1], lh[c - 1]) + 1) / 2 >= 32) {
                lw[c] = (lw[c - 1] + 1) / 2;
                lh[c] = (lh[c - 1] + 1) / 2;
                c++;
            }
            w = lw;
            h = lh;
            n = c;
        }

        int gridW(int i) { return (w[i] + 7) / 8; }

        int gridH(int i) { return (h[i] + 7) / 8; }
    }

    /** Textures that several owners share */
    private final class Shared {
        final GlPool.Tex[] tex;
        final Sizes sizes;
        private int users = 1;

        Shared(GlPool.Tex[] tex, Sizes sizes) {
            this.tex = tex;
            this.sizes = sizes;
        }

        Shared keep() {
            users++;
            return this;
        }

        void drop() {
            if (--users == 0) for (GlPool.Tex t : tex) pool.give(t);
        }
    }

    private static final class Frame {
        Shared picture;
        Shared pyramid;
        double time;
        int compare = -1;       // buffer with the number of changed pixels, -1: known to be new
        long fence;

        Frame copy() {
            Frame f = new Frame();
            f.picture = picture.keep();
            f.pyramid = pyramid.keep();
            f.time = time;
            return f;
        }

        void drop() {
            picture.drop();
            pyramid.drop();
        }
    }

    private static final class Pair {
        int id;
        Frame a, b;
        boolean hold;
        Shared lumaA;           // pyramid of a in the size of this pair
        Sizes sizes;
        GlPool.Tex[] ab, ba;
        GlPool.Tex rough, vectors, pin;
        int stats;
        boolean blank;          // a single picture without motion data
        int slice, slices;
        long fence;
        double sent;
        final ArrayList<Integer> timers = new ArrayList<Integer>();
    }

    private final GlPool pool = new GlPool();
    private final HashMap<String, GlProgram> programs = new HashMap<String, GlProgram>();
    private final int[] frameBuffer = new int[1];
    private final int[] vertexArray = new int[1];
    private final boolean canTime;
    private GlPool.Tex none, nonePin;
    private int noStats;

    private int outW, outH;
    private int step = FIRST_STEP;
    private Sizes sizes;
    private Frame filling;                                          // between beginFrame and endFrame
    private Frame newest;                                           // last one handed in
    private Frame last;                                             // last one analysed
    private final ArrayDeque<Frame> waiting = new ArrayDeque<Frame>();
    private Pair working;                                           // slices left to hand over
    private final ArrayDeque<Pair> running = new ArrayDeque<Pair>(); // on the GPU
    private final ArrayList<Pair> pairs = new ArrayList<Pair>();    // finished, oldest first
    private Pair before;                                            // newest analysed (for motion continuity)
    private GlPool.Tex score;                                       // what we know about fixed screen elements
    private final ArrayDeque<Long> drawing = new ArrayDeque<Long>();
    private final ArrayDeque<Integer> idleTimers = new ArrayDeque<Integer>();

    private int nextId = 1;
    private double interval = 1.0 / 60;                             // smoothed time between game pictures
    private double refresh = 1.0 / 60;
    private Pacer pacer = new Pacer();
    private double gpuCost;
    private int slowCount, heavyCount, easyCount, easyNeeded = 600;
    private int shownId;
    private float shownT = -1;
    private boolean skipped;
    private int captured, presented;
    private boolean off;                                            // no pictures in between: nothing to analyse
    private float sharpness, vibrance, contrast, shadows;

    GlPipeline(Shaders shaders) {
        String version = "#version 310 es\n", common = shaders.read("common.glsl"), match = shaders.read("match.glsl");
        for (String n : new String[] {"luma", "down", "same", "begin", "global", "flow", "stats", "hud", "pin", "rescale", "select", "median"})
            programs.put(n, GlProgram.compute(n, version + common + (n.equals("select") || n.equals("median") ? match : "") + shaders.read(n + ".glsl")));
        programs.put("warp", GlProgram.draw("warp", version + shaders.read("full.vert.glsl"), version + common + shaders.read("warp.frag.glsl")));
        programs.put("enhance", GlProgram.draw("enhance", version + shaders.read("full.vert.glsl"), version + shaders.read("enhance.frag.glsl")));
        String extensions = GLES31.glGetString(GLES31.GL_EXTENSIONS);
        canTime = extensions != null && extensions.contains("GL_EXT_disjoint_timer_query");
        GLES31.glGenFramebuffers(1, frameBuffer, 0);
        GLES31.glGenVertexArrays(1, vertexArray, 0);
        none = pool.texture(GLES31.GL_RGBA16F, 1, 1);
        nonePin = pool.texture(GLES31.GL_R32UI, 1, 1);
        // New textures hold undefined values: set these to zero
        ByteBuffer zero = ByteBuffer.allocateDirect(16).order(ByteOrder.nativeOrder());
        GLES31.glBindTexture(GLES31.GL_TEXTURE_2D, none.id);
        GLES31.glTexSubImage2D(GLES31.GL_TEXTURE_2D, 0, 0, 0, 1, 1, GLES31.GL_RGBA, GLES31.GL_HALF_FLOAT, zero);
        GLES31.glBindTexture(GLES31.GL_TEXTURE_2D, nonePin.id);
        GLES31.glTexSubImage2D(GLES31.GL_TEXTURE_2D, 0, 0, 0, 1, 1, GLES31.GL_RED_INTEGER, GLES31.GL_UNSIGNED_INT, zero);
        noStats = pool.buffer();
        begin(noStats);
        check("setup");
    }

    /** Throws when OpenGL reported an error since the last call */
    void check(String where) {
        int e = GLES31.glGetError();
        if (e != GLES31.GL_NO_ERROR) throw new GlProgram.Failure("OpenGL error 0x" + Integer.toHexString(e) + " (" + where + ")");
    }

    /** True: every game picture is shown once, without motion analysis */
    void setOff(boolean v) { off = v; }

    /** The picture page, each 0..1. All zero: the extra pass is left out. */
    void setPicture(float sharp, float vivid, float contrasty, float bright) {
        sharpness = sharp;
        vibrance = vivid;
        contrast = contrasty;
        shadows = bright;
        redraw();
    }

    // ---------------------------------------------------------------- new pictures

    /** Size of the captured picture. A change forgets all pictures. */
    void setSize(int w, int h) {
        if (w == outW && h == outH) return;
        forget();
        outW = w;
        outH = h;
        sizes = new Sizes(w, h, HEIGHTS[step]);
    }

    /** False when the GPU is behind: skip this picture instead of letting work pile up. */
    boolean canTake() { return waiting.size() + running.size() + (working == null ? 0 : 1) < 3 && waiting.size() < 2; }

    /** Texture for a new picture, attached to the bound frame buffer. Row 0 is the top. */
    int beginFrame() {
        filling = new Frame();
        GlPool.Tex t = pool.texture(GLES31.GL_RGBA8, outW, outH);
        filling.picture = new Shared(new GlPool.Tex[] {t}, sizes);
        GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, frameBuffer[0]);
        GLES31.glFramebufferTexture2D(GLES31.GL_FRAMEBUFFER, GLES31.GL_COLOR_ATTACHMENT0, GLES31.GL_TEXTURE_2D, t.id, 0);
        GLES31.glViewport(0, 0, outW, outH);
        GLES31.glDisable(GLES31.GL_BLEND);
        GLES31.glDisable(GLES31.GL_SCISSOR_TEST);
        return t.id;
    }

    void drawTriangle() {
        GLES31.glBindVertexArray(vertexArray[0]);
        GLES31.glDrawArrays(GLES31.GL_TRIANGLES, 0, 3);
    }

    void endFrame(double time) {
        Frame f = filling;
        filling = null;
        GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, 0);
        barrier();
        f.time = time;
        f.pyramid = makePyramid(f.picture.tex[0], sizes);
        if (newest == null) {
            showStill(f);
        } else if (time <= newest.time) {
            f.drop();
            return;
        } else if (newest.pyramid.sizes == sizes) {
            f.compare = pool.buffer();
            begin(f.compare);
            bindTextures(newest.pyramid.tex[0], f.pyramid.tex[0]);
            GLES31.glBindBufferBase(GLES31.GL_SHADER_STORAGE_BUFFER, 0, f.compare);
            run("same", sizes.w[0], sizes.h[0]);
            f.fence = fence();
        }
        if (newest != null) newest.drop();
        newest = f.copy();
        waiting.add(f);
        GLES31.glFlush();
    }

    /** The first picture: shown as it is until there are two */
    private void showStill(Frame f) {
        Pair p = new Pair();
        p.id = ++nextId;
        p.a = f.copy();
        p.b = f.copy();
        p.hold = true;
        p.blank = true;
        p.sizes = sizes;
        p.lumaA = f.pyramid.keep();
        p.vectors = none;
        p.pin = nonePin;
        p.stats = noStats;
        pairs.add(p);
    }

    private Shared makePyramid(GlPool.Tex picture, Sizes s) {
        GlPool.Tex[] p = new GlPool.Tex[s.n];
        for (int i = 0; i < s.n; i++) {
            p[i] = pool.texture(GLES31.GL_RGBA16F, s.w[i], s.h[i]);
            bindTextures(i == 0 ? picture : p[i - 1]);
            bindOutput(p[i]);
            run(i == 0 ? "luma" : "down", s.w[i], s.h[i]);
        }
        return new Shared(p, s);
    }

    // ---------------------------------------------------------------- moving the work along

    /** True while something waits for the GPU and poll() should be called again soon */
    boolean busy() { return !waiting.isEmpty() || !running.isEmpty(); }

    /** Moves the work along. `refreshed`: a display refresh has just begun, the next slice may go out. */
    void poll(double now, boolean refreshed) {
        while (!running.isEmpty() && signalled(running.peek().fence)) finished(running.poll(), now);
        while (!drawing.isEmpty() && signalled(drawing.peek())) GLES31.glDeleteSync(drawing.poll());
        if (working != null && refreshed) slice(now);
        while (working == null && !waiting.isEmpty()) {
            Frame f = waiting.peek();
            if (f.compare >= 0) {
                if (!signalled(f.fence)) return;
                GLES31.glDeleteSync(f.fence);
                boolean changed = readFirst(f.compare) != 0;
                pool.giveBuffer(f.compare);
                f.compare = -1;
                if (!changed) {                 // the same picture again: the game has not drawn a new one
                    waiting.poll().drop();
                    continue;
                }
            }
            waiting.poll();
            captured++;
            analyse(f, now);
        }
    }

    private static boolean signalled(long fence) {
        int r = GLES31.glClientWaitSync(fence, 0, 0);
        return r == GLES31.GL_ALREADY_SIGNALED || r == GLES31.GL_CONDITION_SATISFIED || r == GLES31.GL_WAIT_FAILED;
    }

    private static long fence() { return GLES31.glFenceSync(GLES31.GL_SYNC_GPU_COMMANDS_COMPLETE, 0); }

    private static int readFirst(int buffer) {
        GLES31.glBindBuffer(GLES31.GL_SHADER_STORAGE_BUFFER, buffer);
        ByteBuffer b = (ByteBuffer) GLES31.glMapBufferRange(GLES31.GL_SHADER_STORAGE_BUFFER, 0, 4, GLES31.GL_MAP_READ_BIT);
        int v = b == null ? 1 : b.order(ByteOrder.nativeOrder()).getInt(0);
        GLES31.glUnmapBuffer(GLES31.GL_SHADER_STORAGE_BUFFER);
        return v;
    }

    private void analyse(Frame b, double now) {
        Frame a = last;
        last = b;
        if (a == null) return;
        Sizes s = b.pyramid.sizes;
        Pair p = new Pair();
        p.id = ++nextId;
        p.sizes = s;
        p.b = b.copy();
        double dt = b.time - a.time;
        p.hold = dt > LONGEST;
        if (!p.hold) interval += (dt - interval) * 0.12;
        // After a change of the analysis size the older picture has the wrong pyramid: make it again
        p.lumaA = a.pyramid.sizes == s ? a.pyramid.keep() : makePyramid(a.picture.tex[0], s);
        p.a = a;                                    // takes over the reference
        if (off && running.isEmpty()) {             // work already on its way must stay in order
            p.blank = true;
            p.hold = false;
            p.vectors = none;
            p.pin = nonePin;
            p.stats = noStats;
            ready(p, now);
            return;
        }
        p.ab = new GlPool.Tex[s.n];
        p.ba = new GlPool.Tex[s.n];
        for (int i = 0; i < s.n; i++) {
            p.ab[i] = pool.texture(GLES31.GL_RGBA16F, s.gridW(i), s.gridH(i));
            p.ba[i] = pool.texture(GLES31.GL_RGBA16F, s.gridW(i), s.gridH(i));
        }
        int cw = (s.w[0] + 1) / 2, ch = (s.h[0] + 1) / 2;
        p.rough = pool.texture(GLES31.GL_RGBA16F, cw, ch);
        p.vectors = pool.texture(GLES31.GL_RGBA16F, cw, ch);
        p.pin = pool.texture(GLES31.GL_R32UI, s.w[0], s.h[0]);
        p.stats = pool.buffer();
        // As many slices as refreshes fit between two game pictures, minus one for safety
        p.slices = Math.max(1, Math.min(3, (int) Math.floor(interval / refresh + 0.1) - 1));
        working = p;
        slice(now);
    }

    private void slice(double now) {
        Pair p = working;
        int timer = startTimer();
        int from = p.slice++;
        if (p.slices == 1) {
            find(p, true);
            find(p, false);
            choose(p);
        } else if (from == 0) {
            find(p, true);
        } else if (from == 1) {
            find(p, false);
            if (p.slices == 2) choose(p);
        } else {
            choose(p);
        }
        if (timer != 0) {
            GLES31.glEndQuery(TIME_ELAPSED);
            p.timers.add(timer);
        }
        if (p.slice >= p.slices) {
            p.sent = now;
            p.fence = fence();
            running.add(p);
            working = null;
        }
        GLES31.glFlush();
    }

    private int startTimer() {
        if (!canTime) return 0;
        int id;
        if (idleTimers.isEmpty()) {
            int[] q = new int[1];
            GLES31.glGenQueries(1, q, 0);
            id = q[0];
        } else id = idleTimers.poll();
        GLES31.glBeginQuery(TIME_ELAPSED, id);
        return id;
    }

    private void finished(Pair p, double now) {
        GLES31.glDeleteSync(p.fence);
        double cost = (now - p.sent) * p.slices;     // rough: it includes waiting for the game
        if (!p.timers.isEmpty()) {
            double sum = 0;
            boolean known = true;
            int[] v = new int[1];
            for (int id : p.timers) {
                GLES31.glGetQueryObjectuiv(id, GLES31.GL_QUERY_RESULT_AVAILABLE, v, 0);
                if (v[0] != 0) {
                    GLES31.glGetQueryObjectuiv(id, GLES31.GL_QUERY_RESULT, v, 0);
                    sum += (v[0] & 0xFFFFFFFFL) * 1e-9;
                } else known = false;
                idleTimers.add(id);
            }
            p.timers.clear();
            GLES31.glGetIntegerv(GPU_DISJOINT, v, 0);
            if (known && v[0] == 0 && sum > 0) cost = sum;
        }
        ready(p, now);
        manage(cost);
    }

    private void ready(Pair p, double now) {
        pairs.add(p);
        if (pairs.size() > 8) drop(pairs.remove(0));
        // Without pictures in between nothing has to wait for the next one: show it as soon as it is there
        double from = p.blank ? p.b.time : p.a.time;
        if (!p.hold) pacer.arrived(Math.min(Math.max(now - from, 0), LONGEST));
    }

    /** Too heavy for this phone while the game runs: analyse a smaller picture. Room to spare: go back up. */
    private void manage(double seconds) {
        gpuCost += (seconds - gpuCost) * 0.1;
        // A game that we slow down ourselves must not make its longer interval look like more room
        double room = Math.min(interval, 1 / 30.0);
        slowCount = gpuCost > room * 0.4 ? slowCount + 1 : 0;
        heavyCount = seconds > room * 0.8 ? heavyCount + 1 : 0;         // far too much: do not wait for the average
        int next = Math.min(step + 1, HEIGHTS.length - 1);
        double growth = Math.pow(HEIGHTS[next] / (double) HEIGHTS[step], 2);
        easyCount = next > step && gpuCost * growth < room * 0.25 ? easyCount + 1 : 0;
        if ((slowCount > 25 || heavyCount > 4) && step > 0) {
            step--;
            easyNeeded = Math.min(easyNeeded * 2, 20000);
        } else if (easyCount > easyNeeded) {
            step = next;
        } else {
            return;
        }
        useStep(step);
    }

    /** 0 = smallest analysis picture */
    void useStep(int n) {
        step = n;
        slowCount = 0;
        heavyCount = 0;
        easyCount = 0;
        gpuCost = 0;
        if (outW > 0) sizes = new Sizes(outW, outH, HEIGHTS[step]);
    }

    // ---------------------------------------------------------------- analysis

    private void begin(int buffer) {
        GLES31.glBindBufferBase(GLES31.GL_SHADER_STORAGE_BUFFER, 0, buffer);
        run("begin", 1, 1);
    }

    /** Motion in one direction, coarse to fine */
    private void find(Pair p, boolean forward) {
        Sizes s = p.sizes;
        int n = s.n, g = Math.min(3, n - 1);
        Pair old = before != null && !before.hold && before.sizes == s && before.b.time == p.a.time ? before : null;
        GlPool.Tex[] a = p.lumaA.tex, b = p.b.pyramid.tex, flow = forward ? p.ab : p.ba;
        if (forward) {
            begin(p.stats);
            // Movement of the whole picture, on a level about an eighth of the size
            bindTextures(a[g], b[g]);
            GLES31.glBindBufferBase(GLES31.GL_SHADER_STORAGE_BUFFER, 0, p.stats);
            run("global", 97, 49);
        }
        GlProgram f = programs.get("flow").use();
        float sign = forward ? 1 : -1;
        for (int i = n - 1; i >= 0; i--) {
            boolean coarse = i < n - 1;
            f.set("size", s.w[i], s.h[i]).set("grid", s.gridW(i), s.gridH(i));
            f.set("coarseGrid", coarse ? s.gridW(i + 1) : 1, coarse ? s.gridH(i + 1) : 1);
            f.set("radius", coarse ? (i == 0 ? 1 : 2) : 6).set("hasCoarse", coarse ? 1 : 0).set("lambda", 0.0003f);
            f.set("overlap", i > 0 ? 4 : 0).set("subpixel", i == 0 ? 1 : 0).set("prevSign", old == null ? 0 : sign);
            f.set("globalScale", sign * (1 << g) / (1 << i));
            bindTextures(forward ? a[i] : b[i], forward ? b[i] : a[i], coarse ? flow[i + 1] : none, old == null ? none : old.ab[i]);
            bindOutput(flow[i]);
            GLES31.glBindBufferBase(GLES31.GL_UNIFORM_BUFFER, 0, p.stats);
            run("flow", s.gridW(i), s.gridH(i));
        }
    }

    /** Fixed screen elements, then one vector per small cell */
    private void choose(Pair p) {
        Sizes s = p.sizes;
        GlPool.Tex a = p.lumaA.tex[0], b = p.b.pyramid.tex[0];
        Pair old = before != null && !before.hold && before.sizes == s && before.b.time == p.a.time ? before : null;
        bindTextures(p.ab[0], a, b);
        GLES31.glBindBufferBase(GLES31.GL_SHADER_STORAGE_BUFFER, 0, p.stats);
        run("stats", s.gridW(0), s.gridH(0));

        int w = s.w[0], h = s.h[0];
        if (score == null || score.w != w || score.h != h) {
            GlPool.Tex scaled = pool.texture(GLES31.GL_R32UI, w, h);
            bindTextures(score == null ? nonePin : score);
            bindOutput(scaled);
            run("rescale", w, h);
            pool.give(score);
            score = scaled;
        }
        GlPool.Tex now = pool.texture(GLES31.GL_R32UI, w, h);
        programs.get("hud").use().set("tolerance", TOLERANCE).set("holdDiff", HOLD_DIFF).set("edgeRate", EDGE_RATE)
                .set("frames", FRAMES).set("established", ESTABLISHED).set("holdDecay", HOLD_DECAY).set("cap", CAP);
        bindTextures(p.a.picture.tex[0], p.b.picture.tex[0], a, b, score);
        bindOutput(now);
        GLES31.glBindBufferBase(GLES31.GL_UNIFORM_BUFFER, 0, p.stats);
        run("hud", w, h);
        pool.give(score);
        score = now;

        programs.get("pin").use().set("pinEdge", PIN_EDGE).set("frames", FRAMES);
        bindTextures(score, old == null ? nonePin : old.pin);
        bindOutput(p.pin);
        run("pin", w, h);

        programs.get("select").use().set("inSize", (float) w, (float) h).set("gridSize", (float) s.gridW(0), (float) s.gridH(0))
                .set("cell", CELL).set("cameraScale", (float) (1 << Math.min(3, s.n - 1)));
        bindTextures(a, b, p.ab[0], p.ba[0], p.pin);
        bindOutput(p.rough);
        GLES31.glBindBufferBase(GLES31.GL_UNIFORM_BUFFER, 0, p.stats);
        run("select", p.rough.w, p.rough.h);

        programs.get("median").use().set("inSize", (float) w, (float) h).set("cell", CELL);
        bindTextures(a, b, p.rough);
        bindOutput(p.vectors);
        run("median", p.vectors.w, p.vectors.h);

        // This pair stays in use for the next one
        if (before != null) release(before);
        before = p;
        p.id = -p.id;                               // marks the second owner, see release()
    }

    private void run(String name, int w, int h) {
        programs.get(name).use();
        if (name.equals("begin")) GLES31.glDispatchCompute(1, 1, 1);
        else GLES31.glDispatchCompute((w + 7) / 8, (h + 7) / 8, 1);
        barrier();
    }

    private static void barrier() {
        GLES31.glMemoryBarrier(GLES31.GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GLES31.GL_TEXTURE_FETCH_BARRIER_BIT
                | GLES31.GL_SHADER_STORAGE_BARRIER_BIT | GLES31.GL_UNIFORM_BARRIER_BIT | GLES31.GL_BUFFER_UPDATE_BARRIER_BIT
                | GLES31.GL_FRAMEBUFFER_BARRIER_BIT);
    }

    private static void bindTextures(GlPool.Tex... t) {
        for (int i = 0; i < t.length; i++) {
            GLES31.glActiveTexture(GLES31.GL_TEXTURE0 + i);
            GLES31.glBindTexture(GLES31.GL_TEXTURE_2D, t[i].id);
        }
        GLES31.glActiveTexture(GLES31.GL_TEXTURE0);
    }

    private static void bindOutput(GlPool.Tex t) { GLES31.glBindImageTexture(0, t.id, 0, false, 0, GLES31.GL_WRITE_ONLY, t.format); }

    // ---------------------------------------------------------------- drawing

    /** Which picture belongs to the refresh at `target`. Draws it into the bound frame buffer; false: nothing new. */
    boolean draw(double target, double refresh, int multiplier, boolean halfRate, int w, int h) {
        this.refresh = refresh;
        if (pairs.isEmpty()) return false;
        double c = pacer.advance(target, refresh, pairs.get(pairs.size() - 1).b.time);
        while (pairs.size() > 1 && pairs.get(0).b.time <= c) drop(pairs.remove(0));
        Pair p = pairs.get(0);
        // Half rate: every second refresh, evenly spaced. Not when the game itself is faster than that.
        if (multiplier == 0 && halfRate && interval > 2 * refresh) {
            skipped = !skipped;
            if (skipped) return false;
        }
        float t = 1;
        if (c < p.b.time) {
            double phase = Math.min(Math.max((c - p.a.time) / (p.b.time - p.a.time), 0), 1);
            if (p.hold) phase = 0;
            else if (p.blank) phase = 1;            // Off: the newer one, at once
            else if (multiplier > 0) phase = Math.floor(phase * multiplier + 0.001) / multiplier;
            t = (float) phase;
        }
        int id = Math.abs(p.id);
        if (drawing.size() >= 2 || (shownId == id && Math.abs(shownT - t) < 0.002f)) return false;
        shownId = id;
        shownT = t;
        picture(p, t, w, h);
        return true;
    }

    private void picture(Pair p, float t, int w, int h) {
        if (sharpness <= 0 && vibrance <= 0 && contrast <= 0 && shadows <= 0) {
            warp(p, t, w, h, true);
            return;
        }
        int[] target = new int[1];
        GLES31.glGetIntegerv(GLES31.GL_FRAMEBUFFER_BINDING, target, 0);
        GlPool.Tex plain = pool.texture(GLES31.GL_RGBA8, w, h);
        GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, frameBuffer[0]);
        GLES31.glFramebufferTexture2D(GLES31.GL_FRAMEBUFFER, GLES31.GL_COLOR_ATTACHMENT0, GLES31.GL_TEXTURE_2D, plain.id, 0);
        warp(p, t, w, h, false);
        GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, target[0]);
        programs.get("enhance").use().set("amount", sharpness, vibrance, contrast, shadows).set("flip", 1);
        bindTextures(plain);
        drawTriangle();
        pool.give(plain);
    }

    /** After the picture from draw() was handed to the display */
    void drawn(boolean ok) {
        if (ok) {
            presented++;
            drawing.add(fence());
        } else redraw();
    }

    /** The screen lost its picture: draw it again even if nothing changed */
    void redraw() { shownT = -1; }

    /** For the check: the moment t between the two newest pictures */
    boolean drawNewest(float t, int w, int h) {
        if (pairs.isEmpty() || pairs.get(pairs.size() - 1).blank) return false;
        warp(pairs.get(pairs.size() - 1), t, w, h, false);
        return true;
    }

    private void warp(Pair p, float t, int w, int h, boolean flip) {
        GLES31.glViewport(0, 0, w, h);
        GLES31.glDisable(GLES31.GL_BLEND);
        programs.get("warp").use().set("outSize", (float) w, (float) h).set("inSize", (float) p.sizes.w[0], (float) p.sizes.h[0])
                .set("t", t).set("singleCost", SINGLE_COST).set("cell", CELL).set("flip", flip ? 1 : 0);
        bindTextures(p.a.picture.tex[0], p.b.picture.tex[0], p.vectors, p.pin, p.lumaA.tex[0]);
        GLES31.glBindBufferBase(GLES31.GL_UNIFORM_BUFFER, 0, p.stats);
        drawTriangle();
    }

    // ---------------------------------------------------------------- housekeeping

    /** A pair has up to two owners: the list for drawing and `before`. The negative id says both still hold it. */
    private void release(Pair p) {
        if (p.id < 0) {
            p.id = -p.id;
            return;
        }
        p.a.drop();
        p.b.drop();
        p.lumaA.drop();
        if (p.blank) return;
        for (GlPool.Tex t : p.ab) pool.give(t);
        for (GlPool.Tex t : p.ba) pool.give(t);
        pool.give(p.rough);
        pool.give(p.vectors);
        pool.give(p.pin);
        pool.giveBuffer(p.stats);
    }

    private void drop(Pair p) { release(p); }

    /** Forget all pictures (new size) */
    private void forget() {
        for (Pair p : running) {
            GLES31.glDeleteSync(p.fence);
            idleTimers.addAll(p.timers);
            release(p);
        }
        running.clear();
        if (working != null) {
            idleTimers.addAll(working.timers);
            release(working);
            working = null;
        }
        for (Pair p : pairs) release(p);
        pairs.clear();
        if (before != null) release(before);
        before = null;
        for (Frame f : waiting) {
            if (f.compare >= 0) {
                GLES31.glDeleteSync(f.fence);
                pool.giveBuffer(f.compare);
            }
            f.drop();
        }
        waiting.clear();
        if (newest != null) newest.drop();
        newest = null;
        if (last != null) last.drop();
        last = null;
        pool.give(score);
        score = null;
        pacer = new Pacer();
        shownId = 0;
        shownT = -1;
        pool.forget();
    }

    int analysisHeight() { return outW == 0 ? 0 : Math.min(sizes.w[0], sizes.h[0]); }

    /** New game pictures and shown pictures since the last call */
    int[] takeCounts() {
        int[] r = {captured, presented};
        captured = 0;
        presented = 0;
        return r;
    }

    void delete() {
        forget();
        while (!drawing.isEmpty()) GLES31.glDeleteSync(drawing.poll());
        for (int q : idleTimers) GLES31.glDeleteQueries(1, new int[] {q}, 0);
        idleTimers.clear();
        GLES31.glDeleteTextures(2, new int[] {none.id, nonePin.id}, 0);
        pool.delete();
        GLES31.glDeleteFramebuffers(1, frameBuffer, 0);
        GLES31.glDeleteVertexArrays(1, vertexArray, 0);
        for (GlProgram p : programs.values()) p.delete();
        programs.clear();
    }
}
