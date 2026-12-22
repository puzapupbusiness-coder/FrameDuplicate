package app.frameduplicate.android;

import android.opengl.GLES31;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashMap;

/** Reuses textures and buffers. Making new ones in the middle of a game costs time and causes hitches. */
final class GlPool {
    static final int STATS_SIZE = 32;   // counters of a pair and the camera shift, see begin.glsl

    static final class Tex {
        final int id, format, w, h;
        private int epoch;

        Tex(int id, int format, int w, int h) {
            this.id = id;
            this.format = format;
            this.w = w;
            this.h = h;
        }
    }

    private final HashMap<Long, ArrayDeque<Tex>> free = new HashMap<Long, ArrayDeque<Tex>>();
    private final ArrayDeque<Integer> buffers = new ArrayDeque<Integer>();
    private final ArrayList<Integer> allBuffers = new ArrayList<Integer>();
    private int epoch;

    private static long key(int format, int w, int h) { return ((long) format << 32) | ((long) w << 16) | h; }

    /** OpenGL runs our work in order, so a texture can be handed out again as soon as nobody needs its content. */
    Tex texture(int format, int w, int h) {
        w = Math.max(w, 1);
        h = Math.max(h, 1);
        ArrayDeque<Tex> list = free.get(key(format, w, h));
        if (list != null && !list.isEmpty()) return list.pop();
        int[] id = new int[1];
        GLES31.glGenTextures(1, id, 0);
        GLES31.glActiveTexture(GLES31.GL_TEXTURE0);
        GLES31.glBindTexture(GLES31.GL_TEXTURE_2D, id[0]);
        GLES31.glTexStorage2D(GLES31.GL_TEXTURE_2D, 1, format, w, h);
        int filter = format == GLES31.GL_R32UI ? GLES31.GL_NEAREST : GLES31.GL_LINEAR;
        GLES31.glTexParameteri(GLES31.GL_TEXTURE_2D, GLES31.GL_TEXTURE_MIN_FILTER, filter);
        GLES31.glTexParameteri(GLES31.GL_TEXTURE_2D, GLES31.GL_TEXTURE_MAG_FILTER, filter);
        GLES31.glTexParameteri(GLES31.GL_TEXTURE_2D, GLES31.GL_TEXTURE_WRAP_S, GLES31.GL_CLAMP_TO_EDGE);
        GLES31.glTexParameteri(GLES31.GL_TEXTURE_2D, GLES31.GL_TEXTURE_WRAP_T, GLES31.GL_CLAMP_TO_EDGE);
        Tex t = new Tex(id[0], format, w, h);
        t.epoch = epoch;
        return t;
    }

    void give(Tex t) {
        if (t == null) return;
        if (t.epoch != epoch) {      // a size that is no longer in use
            GLES31.glDeleteTextures(1, new int[] {t.id}, 0);
            return;
        }
        long k = key(t.format, t.w, t.h);
        ArrayDeque<Tex> list = free.get(k);
        if (list == null) {
            list = new ArrayDeque<Tex>();
            free.put(k, list);
        }
        list.push(t);
    }

    int buffer() {
        if (!buffers.isEmpty()) return buffers.pop();
        int[] id = new int[1];
        GLES31.glGenBuffers(1, id, 0);
        GLES31.glBindBuffer(GLES31.GL_SHADER_STORAGE_BUFFER, id[0]);
        GLES31.glBufferData(GLES31.GL_SHADER_STORAGE_BUFFER, STATS_SIZE, null, GLES31.GL_DYNAMIC_COPY);
        allBuffers.add(id[0]);
        return id[0];
    }

    void giveBuffer(int id) { buffers.push(id); }

    /** Sizes changed: free what is idle now, and the rest when it comes back */
    void forget() {
        epoch++;
        for (ArrayDeque<Tex> list : free.values())
            for (Tex t : list) GLES31.glDeleteTextures(1, new int[] {t.id}, 0);
        free.clear();
    }

    void delete() {
        forget();
        for (int b : allBuffers) GLES31.glDeleteBuffers(1, new int[] {b}, 0);
        allBuffers.clear();
        buffers.clear();
    }
}
