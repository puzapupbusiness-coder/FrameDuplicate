package app.frameduplicate.android;

import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpHandler;
import com.sun.net.httpserver.HttpServer;

import java.io.File;
import java.io.IOException;
import java.net.InetSocketAddress;
import java.nio.file.Files;
import java.security.MessageDigest;
import java.util.Arrays;

/** The parts of the app that need no phone. Run by ci.sh. */
public final class ShellTest {
    private static int failed;

    private static void ok(String what, boolean good) {
        System.out.println((good ? "ok    " : "FAIL  ") + what);
        if (!good) ++failed;
    }

    private static String answer(String tag, String file, String url, long size, String digest) {
        return "{\"tag_name\":\"" + tag + "\",\"assets\":[{\"name\":\"FrameDuplicate.exe\",\"size\":1,\"digest\":null,\"browser_download_url\":\"x\"},"
                + "{\"name\":\"" + file + "\",\"size\":" + size + ",\"digest\":" + (digest == null ? "null" : "\"" + digest + "\"") + ",\"browser_download_url\":\"" + url + "\"}]}";
    }

    private static String refused(String json, boolean ownOnly) {
        try {
            final Release r = Release.parse(json, "4.39", ownOnly);
            return r == null ? "none" : "taken";
        } catch (IOException e) {
            return e.getMessage();
        }
    }

    public static void main(String[] a) {
        try {
            run();
        } catch (Exception e) {
            e.printStackTrace();
            failed = 1;
        }
        System.exit(failed == 0 ? 0 : 1);     // also ends the server
    }

    private static void run() throws Exception {
        ok("version order", Release.newer("4.40", "4.39") && Release.newer("4.36", "4.9") && Release.newer("5", "4.39") && Release.newer("4.39.1", "4.39")
                && !Release.newer("4.39", "4.39") && !Release.newer("4.9", "4.36") && !Release.newer("x", "4") && !Release.newer("", "4") && !Release.newer("4.", "3"));

        final byte[] data = new byte[300000];
        new java.util.Random(1).nextBytes(data);
        final StringBuilder hex = new StringBuilder();
        for (byte b : MessageDigest.getInstance("SHA-256").digest(data)) hex.append(String.format("%02x", b));
        final String sum = "sha256:" + hex, name = Release.FILE, own = "https://github.com/puzapupbusiness-coder/FrameDuplicate/releases/download/v4.42/" + name;
        ok("a new version is found", refused(answer("v4.42", name, own, 5, sum), true).equals("taken"));
        ok("same version", refused(answer("v4.39", name, own, 5, sum), true).equals("none"));
        ok("no Android file yet", refused(answer("v4.42", "FrameDuplicate-Mac.dmg", own, 5, sum), true).equals("none"));
        ok("another address", refused(answer("v4.42", name, "https://github.com/someone/FrameDuplicate/releases/download/v4.42/" + name, 5, sum), true).startsWith("The new"));
        ok("no checksum", refused(answer("v4.42", name, own, 5, null), true).startsWith("The new"));
        ok("not JSON", refused("<html>", true).startsWith("The answer"));

        final HttpServer s = HttpServer.create(new InetSocketAddress("127.0.0.1", 0), 0);
        final String base = "http://127.0.0.1:" + s.getAddress().getPort();
        final String good = answer("v9.9", name, base + "/file", data.length, sum);
        final String bad = answer("v9.9", name, base + "/file", data.length, "sha256:" + hex.reverse());
        final String shorter = answer("v9.9", name, base + "/file", data.length - 1, sum);
        s.createContext("/", new HttpHandler() {
            @Override
            public void handle(HttpExchange x) throws IOException {
                final String p = x.getRequestURI().getPath();
                final byte[] out = p.equals("/file") ? data : p.equals("/good") ? good.getBytes() : p.equals("/bad") ? bad.getBytes() : p.equals("/short") ? shorter.getBytes() : null;
                x.sendResponseHeaders(out == null ? 404 : 200, out == null ? -1 : out.length);
                if (out != null) x.getResponseBody().write(out);
                x.close();
            }
        });
        s.start();
        final File f = File.createTempFile("frameduplicate", ".apk");
        final int[] percent = {0};
        final Release.Progress p = new Release.Progress() {
            @Override
            public void at(int v) {
                percent[0] = v;
            }
        };
        Release.find(base + "/good", "4.39", false).download(f, p);
        ok("download", Arrays.equals(Files.readAllBytes(f.toPath()), data) && percent[0] == 100);
        for (String kind : new String[]{"bad", "short", "missing"}) {
            f.createNewFile();
            String said = "";
            try {
                Release.find(base + "/" + kind, "4.39", false).download(f, p);
            } catch (IOException e) {
                said = e.getMessage();
            }
            ok(kind + ": " + said, !said.isEmpty() && (kind.equals("missing") || !f.exists()));
        }
        s.stop(0);
        f.delete();

        final Aside aside = new Aside();
        boolean on = false;
        for (int t = 0; t <= 4000; t += 500) on = aside.update(true, 119, 120, t);
        ok("steps aside at display speed", on);
        for (int t = 4500; t <= 6000; t += 500) on = aside.update(true, 60, 120, t);
        ok("comes back when the game slows down", !on);
        ok("never with a fixed multiplier", !aside.update(false, 200, 120, 9000));

        ok("old versions", OldVersions.ours("app.frameboost.android", "app.frameduplicate.android") && OldVersions.ours("app.frameduplicate.old", "app.frameduplicate.android")
                && !OldVersions.ours("app.frameduplicate.android", "app.frameduplicate.android") && !OldVersions.ours("com.game", "app.frameduplicate.android"));
        final int m = 0xF808F0, g = 0x10F00C;
        ok("marker", MarkerView.matches(new int[]{m, g, g, m}) && MarkerView.matches(new int[]{g, m, m, g})
                && !MarkerView.matches(new int[]{m, m, g, g}) && !MarkerView.matches(new int[]{0, 0, 0, 0}) && !MarkerView.matches(new int[]{0x808080, g, g, 0x808080}));
        for (Text t : Text.values()) {
            final String en = t.in(false), tr = t.in(true);
            if (count(en) != count(tr) || en.isEmpty() || tr.isEmpty()) ok("text " + t, false);
        }
        String.format(Text.UPDATE_LOADING.in(true), 5);
        String.format(Text.UPDATE_LOADING.in(false), 5);
    }

    private static int count(String s) {
        return s.replace("%%", "").split("%", -1).length;
    }
}
