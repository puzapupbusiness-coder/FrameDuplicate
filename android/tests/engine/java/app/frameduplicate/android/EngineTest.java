package app.frameduplicate.android;

import android.opengl.GLES31;

import java.io.DataInputStream;
import java.io.FileInputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;

/**
 * Runs the real GlPipeline and shaders on recorded pictures.
 * Arguments: folder with the shaders, analysis step (index into HEIGHTS, or a height), files with six 1280x720 RGB
 * pictures: the moments 0, 1, 2, 3, 4 of a scene and the true picture for 3.5.
 */
final class EngineTest {
    static final int W = 1280, H = 720;
    static double clock = 10;

    static ByteBuffer rgba(byte[] raw, int n, boolean turned) {
        ByteBuffer b = ByteBuffer.allocateDirect(W * H * 4);
        for (int i = 0; i < W * H; i++) {
            int j = (n * W * H + (turned ? (i % H) * W + (W - 1 - i / H) : i)) * 3;
            b.put(raw[j]).put(raw[j + 1]).put(raw[j + 2]).put((byte) 255);
        }
        b.flip();
        return b;
    }

    static void submit(GlPipeline p, ByteBuffer pixels, int w, int h, double time) {
        int t = p.beginFrame();
        GLES31.glBindTexture(GLES31.GL_TEXTURE_2D, t);
        GLES31.glTexSubImage2D(GLES31.GL_TEXTURE_2D, 0, 0, 0, w, h, GLES31.GL_RGBA, GLES31.GL_UNSIGNED_BYTE, pixels);
        p.endFrame(time);
    }

    static void settle(GlPipeline p) {
        for (int i = 0; i < 12; i++) {
            GLES31.glFinish();
            p.poll(clock += 0.001, true);
        }
    }

    static int target(int w, int h) {
        int[] v = new int[1];
        GLES31.glGenTextures(1, v, 0);
        GLES31.glActiveTexture(GLES31.GL_TEXTURE0);
        GLES31.glBindTexture(GLES31.GL_TEXTURE_2D, v[0]);
        GLES31.glTexStorage2D(GLES31.GL_TEXTURE_2D, 1, GLES31.GL_RGBA8, w, h);
        int tex = v[0];
        GLES31.glGenFramebuffers(1, v, 0);
        GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, v[0]);
        GLES31.glFramebufferTexture2D(GLES31.GL_FRAMEBUFFER, GLES31.GL_COLOR_ATTACHMENT0, GLES31.GL_TEXTURE_2D, tex, 0);
        return v[0];
    }

    static ByteBuffer pixels(int w, int h) {
        ByteBuffer out = ByteBuffer.allocateDirect(w * h * 4);
        GLES31.glReadPixels(0, 0, w, h, GLES31.GL_RGBA, GLES31.GL_UNSIGNED_BYTE, out);
        return out;
    }

    static double psnr(ByteBuffer a, ByteBuffer b, boolean flipped, int w, int h) {
        double e = 0;
        for (int i = 0; i < w * h; i++) {
            int j = flipped ? (h - 1 - i / w) * w + i % w : i;
            for (int k = 0; k < 3; k++) {
                double d = (a.get(i * 4 + k) & 255) - (b.get(j * 4 + k) & 255);
                e += d * d;
            }
        }
        return 10 * Math.log10(65025 / (e / (w * h * 3.0) + 1e-6));
    }

    static void expect(boolean ok, String what) {
        System.out.println((ok ? "ok    " : "FAIL  ") + what);
        if (!ok) System.exit(1);
    }

    public static void main(String[] args) throws Exception {
        System.loadLibrary("gles");
        if (!GLES31.open()) throw new Error("no OpenGL ES 3.1");
        String dir = args[0];
        int step = Integer.parseInt(args[1]);
        boolean turned = args[2].equals("portrait"), logic = args[2].equals("logic");
        GlPipeline.Shaders shaders = n -> {
            try {
                return new String(Files.readAllBytes(Paths.get(dir, n)), StandardCharsets.UTF_8);
            } catch (Exception e) {
                throw new Error(e);
            }
        };
        if (step >= GlPipeline.HEIGHTS.length) {
            GlPipeline.HEIGHTS[4] = step;
            step = 4;
        }
        int w = turned ? H : W, h = turned ? W : H;
        double sum = 0;
        for (int f = turned || logic ? 3 : 2; f < args.length; f++) {
            byte[] raw = new byte[6 * W * H * 3];
            try (DataInputStream in = new DataInputStream(new FileInputStream(args[f]))) {
                in.readFully(raw);
            }
            GlPipeline p = new GlPipeline(shaders);
            p.useStep(step);
            p.setSize(w, h);
            int fb = target(w, h);
            if (logic) {
                logic(p, raw, fb);
                p.delete();
                String v = "#version 310 es\n";
                GlProgram.draw("copy", v + shaders.read("full.vert.glsl"), v + shaders.read("copy.frag.glsl")).delete();
                p = new GlPipeline(shaders);       // start again after everything was freed
                p.delete();
                expect(GLES31.glGetError() == 0, "no OpenGL error at the end");
                return;
            }
            for (int i = 0; i < 5; i++) {
                submit(p, rgba(raw, i, turned), w, h, clock = 10 + i / 30.0);
                settle(p);
            }
            GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, fb);
            if (!p.drawNewest(0.5f, w, h)) throw new Error("no picture");
            double q = psnr(pixels(w, h), rgba(raw, 5, turned), false, w, h);
            p.check("test");
            System.out.printf("%s %.2f | ", Paths.get(args[f]).getFileName().toString().replace(".raw", ""), q);
            System.out.flush();
            sum += q;
            p.delete();
        }
        System.out.printf("%nMEAN %.3f%n", sum / (args.length - (turned ? 3 : 2)));
    }

    /** What enhance.frag.glsl should make of a picture, computed here once more */
    static ByteBuffer enhanced(ByteBuffer in, double s, double v, double c, double d) {
        ByteBuffer out = ByteBuffer.allocateDirect(W * H * 4);
        double[] q = new double[3];
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            for (int k = 0; k < 3; k++) {
                double e = at(in, x, y, k), up = at(in, x, y - 1, k), l = at(in, x - 1, y, k), r = at(in, x + 1, y, k), dn = at(in, x, y + 1, k);
                double mn = Math.min(e, Math.min(Math.min(up, dn), Math.min(l, r))), mx = Math.max(e, Math.max(Math.max(up, dn), Math.max(l, r)));
                double w = -0.2 * s * Math.sqrt(sat(Math.min(mn, 1 - mx) / Math.max(mx, 1 / 255.0)));
                q[k] = sat((e + w * (up + l + r + dn)) / (1 + 4 * w));
            }
            double lum = luma(q), g = 1 - 0.45 * d * (1 - lum) * (1 - lum), base = Math.max(lum, 1 / 255.0);
            double lift = d > 0 ? Math.min(Math.pow(base, g) / base, 4) : 1;
            for (int k = 0; k < 3; k++) {
                q[k] = sat(q[k] * lift);
                q[k] += (q[k] * q[k] * (3 - 2 * q[k]) - q[k]) * 0.6 * c;
            }
            lum = luma(q);
            double dull = 1 - Math.max(q[0], Math.max(q[1], q[2])) + Math.min(q[0], Math.min(q[1], q[2]));
            for (int k = 0; k < 3; k++) out.put((y * W + x) * 4 + k, (byte) Math.round(255 * sat(lum + (q[k] - lum) * (1 + 0.9 * v * dull))));
        }
        return out;
    }

    static double at(ByteBuffer b, int x, int y, int k) {
        return (b.get((Math.max(0, Math.min(H - 1, y)) * W + Math.max(0, Math.min(W - 1, x))) * 4 + k) & 255) / 255.0;
    }

    static double sat(double x) { return Math.max(0, Math.min(1, x)); }

    static double luma(double[] c) { return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]; }

    /** Mean difference between neighbours */
    static double detail(ByteBuffer b) {
        double e = 0;
        for (int y = 0; y < H; y++) for (int x = 1; x < W; x++) e += Math.abs(at(b, x, y, 1) - at(b, x - 1, y, 1));
        return e / W / H;
    }

    static ByteBuffer shot(GlPipeline p, int fb, double t) {
        GLES31.glFinish();
        p.poll(t, true);                        // lets go of the pictures already drawn
        GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, fb);
        if (!p.draw(t, 1 / 120.0, 2, false, W, H)) return null;
        p.drawn(true);
        return pixels(W, H);                    // also fails if the engine forgot to bind the output again
    }

    /** The picture page and "Off" */
    static double look(GlPipeline p, ByteBuffer[] pic, int fb, double t) {
        final double hz = 1 / 120.0;
        // the game stands still and shows pic[2]
        p.setPicture(0, 0, 0, 0);
        ByteBuffer plain = shot(p, fb, t += hz);
        expect(plain != null && psnr(plain, pic[2], true, W, H) > 100, "everything at zero leaves the picture as it is");
        float[][] all = {{0.6f, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}, {0.4f, 0.45f, 0.2f, 0}, {1, 1, 1, 1}};
        String[] names = {"sharpening", "vibrance", "contrast", "brighter dark areas", "a mixture", "everything at once"};
        for (int i = 0; i < all.length; i++) {
            float[] a = all[i];
            p.setPicture(a[0], a[1], a[2], a[3]);
            ByteBuffer got = shot(p, fb, t += hz);
            expect(got != null, names[i] + ": seen at once in a game that stands still");
            double q = psnr(got, enhanced(pic[2], a[0], a[1], a[2], a[3]), true, W, H);
            expect(q > 48, String.format("%s: as computed by hand (%.1f dB)", names[i], q));
            if (i == 0) {
                double before = detail(plain), after = detail(got);
                expect(after > before * 1.08, String.format("sharpening raises the local contrast (%.4f -> %.4f)", before, after));
            }
        }
        expect(shot(p, fb, t += hz) == null, "and nothing is drawn again after that");
        p.check("picture page");
        // A generated picture gets the same as a real one
        p.setPicture(0.6f, 0, 0, 0);
        int real = 0, made = 0;
        double least = 9;
        for (int pass = 0; pass < 2; pass++) {
            // Off: every picture of the game once, untouched
            p.setOff(pass == 1);
            if (pass == 1) p.setPicture(0, 0, 0, 0);
            int exact = 0, shown = 0;
            double late = 0;
            for (int r = 0; r < 160; r++, t += hz) {
                if (r % 4 == 0 && p.canTake()) submit(p, pic[r / 4 % 5], W, H, t);
                GLES31.glFinish();
                GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, fb);
                if (p.draw(t + 2 * hz, hz, pass == 1 ? 1 : 2, false, W, H)) {
                    p.drawn(true);
                    if (r >= 80) {
                        shown++;
                        ByteBuffer got = pixels(W, H);
                        if (pass == 0) {
                            double sharp = detail(got), most = 0;
                            for (int k = 0; k < 5; k++) if (psnr(got, enhanced(pic[k], 0.6, 0, 0, 0), true, W, H) > 48) most = 1;
                            if (most == 1) real++; else made++;
                            least = Math.min(least, sharp / detail(pic[0]));
                        } else if (psnr(got, pic[r / 4 % 5], true, W, H) > 100) exact++;
                    }
                }
                p.poll(t, true);
                GLES31.glFinish();
                p.poll(t + 0.002, false);
            }
            if (pass == 0) {
                System.out.printf("      sharpened: %d real, %d generated, least detail %.2f of the original%n", real, made, least);
                expect(real >= 15 && made >= 15 && least > 1.02, "real and generated pictures are both sharpened");
            } else {
                expect(shown >= 19 && shown <= 21, "Off shows every picture once (" + shown + " of 20)");
                expect(exact == shown, "Off shows the newest picture, untouched (" + exact + ")");
            }
        }
        p.setOff(false);
        p.check("off");
        return t;
    }

    /** Timing and bookkeeping: repeated pictures, pause, change of size, sliced work */
    static void logic(GlPipeline p, byte[] raw, int fb) {
        final double hz = 1 / 120.0;
        // a 30 FPS game that hands in every picture twice, on a 120 Hz display
        double t = 100;
        int shown = 0, drawnSame = 0;
        ByteBuffer[] pic = new ByteBuffer[5];
        for (int i = 0; i < 5; i++) pic[i] = rgba(raw, i, false);
        for (int r = 0; r < 240; r++, t += hz) {
            clock = t;
            if (r % 2 == 0 && p.canTake()) {
                int k = (r / 4) % 8;
                submit(p, pic[k < 5 ? k : 8 - k], W, H, t);
            }
            GLES31.glFinish();
            GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, fb);
            if (p.draw(t + 2 * hz, hz, 0, false, W, H)) {
                p.drawn(true);
                if (r >= 120) shown++;
            }
            p.poll(t, true);
            GLES31.glFinish();
            p.poll(t + 0.002, false);
            if (r == 119) p.takeCounts();
        }
        int[] c = p.takeCounts();
        p.check("logic");
        System.out.println("      in one second: game " + c[0] + ", shown " + c[1]);
        expect(c[0] >= 28 && c[0] <= 31, "repeated pictures are not counted as new ones");
        expect(c[1] >= 112, "a picture for nearly every refresh of 120");
        // half rate
        for (int r = 0; r < 120; r++, t += hz) {
            if (r % 4 == 0 && p.canTake()) {
                int k = (r / 4) % 8;
                submit(p, pic[k < 5 ? k : 8 - k], W, H, t);
            }
            GLES31.glFinish();
            GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, fb);
            if (p.draw(t + 2 * hz, hz, 0, true, W, H)) p.drawn(true);
            p.poll(t, true);
            GLES31.glFinish();
            p.poll(t + 0.002, false);
        }
        c = p.takeCounts();
        expect(c[1] >= 56 && c[1] <= 60, "half rate shows " + c[1]);
        // the game stops: its last picture stays, exactly
        submit(p, pic[2], W, H, t);
        for (int r = 0; r < 60; r++, t += hz) {
            GLES31.glFinish();
            GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, fb);
            if (p.draw(t + 2 * hz, hz, 0, false, W, H)) p.drawn(true);
            p.poll(t, true);
        }
        GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, fb);
        expect(psnr(pixels(W, H), pic[2], true, W, H) > 60, "a paused game shows its last real picture, right way up");
        p.takeCounts();
        for (int r = 0; r < 20; r++, t += hz) if (p.draw(t + 2 * hz, hz, 0, false, W, H)) p.drawn(true);
        expect(p.takeCounts()[1] == 0, "nothing is drawn while nothing changes");
        p.redraw();
        expect(p.draw(t + 2 * hz, hz, 0, false, W, H), "drawn again for a new output");
        p.drawn(true);
        t = look(p, pic, fb, t);
        // analysis size changes on the way, then another picture size
        for (int i = 0; i < 12; i++, t += 1 / 30.0) {
            p.useStep(i % 5);
            submit(p, pic[i % 5], W, H, t);
            settle(p);
        }
        p.check("steps");
        p.setSize(640, 360);
        for (int i = 0; i < 4; i++, t += 1 / 30.0) {
            submit(p, pic[i], 640, 360, t);
            clock = t;
            settle(p);
        }
        GLES31.glBindFramebuffer(GLES31.GL_FRAMEBUFFER, fb);
        expect(p.drawNewest(0.5f, 640, 360), "goes on after a change of size");
        p.check("size");
    }
}
