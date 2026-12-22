package app.frameduplicate.android;

import android.opengl.GLES31;

import java.util.HashMap;

/** One GPU program. Uniforms are set by name; the ones a driver removed are skipped. */
final class GlProgram {
    static final class Failure extends RuntimeException {
        Failure(String text) { super(text); }
    }

    private final int id;
    private final HashMap<String, Integer> places = new HashMap<String, Integer>();

    private GlProgram(int id) { this.id = id; }

    static GlProgram compute(String name, String source) {
        return link(name, new int[] {shader(name, GLES31.GL_COMPUTE_SHADER, source)});
    }

    static GlProgram draw(String name, String vertex, String fragment) {
        return link(name, new int[] {shader(name, GLES31.GL_VERTEX_SHADER, vertex), shader(name, GLES31.GL_FRAGMENT_SHADER, fragment)});
    }

    private static int shader(String name, int type, String source) {
        int s = GLES31.glCreateShader(type);
        GLES31.glShaderSource(s, source);
        GLES31.glCompileShader(s);
        int[] ok = new int[1];
        GLES31.glGetShaderiv(s, GLES31.GL_COMPILE_STATUS, ok, 0);
        if (ok[0] == 0) throw new Failure("Shader " + name + ": " + GLES31.glGetShaderInfoLog(s));
        return s;
    }

    private static GlProgram link(String name, int[] shaders) {
        int p = GLES31.glCreateProgram();
        for (int s : shaders) GLES31.glAttachShader(p, s);
        GLES31.glLinkProgram(p);
        for (int s : shaders) GLES31.glDeleteShader(s);
        int[] ok = new int[1];
        GLES31.glGetProgramiv(p, GLES31.GL_LINK_STATUS, ok, 0);
        if (ok[0] == 0) throw new Failure("Program " + name + ": " + GLES31.glGetProgramInfoLog(p));
        return new GlProgram(p);
    }

    GlProgram use() {
        GLES31.glUseProgram(id);
        return this;
    }

    private int place(String name) {
        Integer p = places.get(name);
        if (p == null) {
            p = GLES31.glGetUniformLocation(id, name);
            places.put(name, p);
        }
        return p;
    }

    GlProgram set(String name, int v) {
        GLES31.glUniform1i(place(name), v);
        return this;
    }

    GlProgram set(String name, float v) {
        GLES31.glUniform1f(place(name), v);
        return this;
    }

    GlProgram set(String name, int x, int y) {
        GLES31.glUniform2i(place(name), x, y);
        return this;
    }

    GlProgram set(String name, float x, float y) {
        GLES31.glUniform2f(place(name), x, y);
        return this;
    }

    GlProgram set(String name, float x, float y, float z, float w) {
        GLES31.glUniform4f(place(name), x, y, z, w);
        return this;
    }

    GlProgram matrix(String name, float[] m) {
        GLES31.glUniformMatrix4fv(place(name), 1, false, m, 0);
        return this;
    }

    void delete() { GLES31.glDeleteProgram(id); }
}
