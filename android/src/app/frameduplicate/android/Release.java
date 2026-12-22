package app.frameduplicate.android;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Locale;

/** A version on GitHub that is newer than this one. No Android screens or services here: tested on a computer. */
final class Release {
    static final String PAGE = "https://github.com/puzapupbusiness-coder/FrameDuplicate/releases/latest";
    static final String FILE = "FrameDuplicate-Android.apk";
    private static final String OWN = "https://github.com/puzapupbusiness-coder/frameduplicate/releases/download/";
    private static final long LARGEST = 200L << 20;

    interface Progress {
        void at(int percent);
    }

    final String version;
    final String url;
    final long size;
    final String sha256;

    private Release(String version, String url, long size, String sha256) {
        this.version = version;
        this.url = url;
        this.size = size;
        this.sha256 = sha256;
    }

    /** "4.36" is newer than "4.9" */
    static boolean newer(String a, String b) {
        final int[] x = numbers(a), y = numbers(b);
        if (x == null || y == null) return false;
        for (int i = 0; i < Math.max(x.length, y.length); ++i) {
            final int p = i < x.length ? x[i] : 0, q = i < y.length ? y[i] : 0;
            if (p != q) return p > q;
        }
        return false;
    }

    private static int[] numbers(String s) {
        final String[] parts = s.split("\\.", -1);
        final int[] n = new int[parts.length];
        for (int i = 0; i < parts.length; ++i) {
            if (!parts[i].matches("[0-9]{1,6}")) return null;
            n[i] = Integer.parseInt(parts[i]);
        }
        return n;
    }

    /** The newest release if it is newer than `current`, otherwise null. `ownFilesOnly` is off only in tests. */
    static Release find(String api, String current, boolean ownFilesOnly) throws IOException {
        final HttpURLConnection c = open(api);
        try {
            c.setRequestProperty("Accept", "application/vnd.github+json");
            if (c.getResponseCode() != 200) throw new IOException("The server did not answer.");
            final ByteArrayOutputStream text = new ByteArrayOutputStream();
            try (InputStream in = c.getInputStream()) {
                final byte[] b = new byte[16384];
                for (int n; (n = in.read(b)) > 0 && text.size() < 4 << 20; ) text.write(b, 0, n);
            }
            return parse(new String(text.toByteArray(), StandardCharsets.UTF_8), current, ownFilesOnly);
        } finally {
            c.disconnect();
        }
    }

    static Release parse(String json, String current, boolean ownFilesOnly) throws IOException {
        try {
            final JSONObject answer = new JSONObject(json);
            final String tag = answer.getString("tag_name");
            final String version = tag.startsWith("v") ? tag.substring(1) : tag;
            if (!newer(version, current)) return null;
            final JSONArray assets = answer.getJSONArray("assets");
            for (int i = 0; i < assets.length(); ++i) {
                final JSONObject a = assets.getJSONObject(i);
                if (!a.getString("name").equals(FILE)) continue;
                final String url = a.getString("browser_download_url"), digest = a.optString("digest", "");
                final long size = a.getLong("size");
                if (!digest.matches("sha256:[0-9a-f]{64}") || size <= 0 || size > LARGEST
                        || ownFilesOnly && !url.toLowerCase(Locale.ROOT).startsWith(OWN)) {
                    throw new IOException("The new version has no usable file.");
                }
                return new Release(version, url, size, digest.substring(7));
            }
            return null;    // the Android file is added a little later than the others: nothing to install yet
        } catch (JSONException e) {
            throw new IOException("The answer could not be read.", e);
        }
    }

    /** Downloads into `file`. Leaves nothing behind when the size or the checksum is wrong. */
    void download(File file, Progress progress) throws IOException {
        boolean good = false;
        final HttpURLConnection c = open(url);
        try {
            if (c.getResponseCode() != 200) throw new IOException("The server did not answer.");
            final MessageDigest sum = MessageDigest.getInstance("SHA-256");
            long total = 0;
            try (InputStream in = c.getInputStream(); FileOutputStream out = new FileOutputStream(file)) {
                final byte[] b = new byte[65536];
                for (int n; (n = in.read(b)) > 0; ) {
                    total += n;
                    if (total > size) break;
                    out.write(b, 0, n);
                    sum.update(b, 0, n);
                    progress.at((int) (total * 100 / size));
                }
            }
            final StringBuilder hex = new StringBuilder();
            for (byte x : sum.digest()) hex.append(String.format(Locale.ROOT, "%02x", x));
            if (total != size || !hex.toString().equals(sha256)) throw new IOException("The download is damaged.");
            good = true;
        } catch (NoSuchAlgorithmException e) {
            throw new IOException(e);
        } finally {
            c.disconnect();
            if (!good) file.delete();
        }
    }

    private static HttpURLConnection open(String address) throws IOException {
        final HttpURLConnection c = (HttpURLConnection) new URL(address).openConnection();
        c.setConnectTimeout(15000);
        c.setReadTimeout(20000);
        c.setUseCaches(false);
        c.setRequestProperty("User-Agent", "FrameDuplicate");
        return c;
    }
}
