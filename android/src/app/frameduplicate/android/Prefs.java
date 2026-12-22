package app.frameduplicate.android;

import android.content.Context;
import android.content.SharedPreferences;

import java.util.Locale;

/** The user's choices */
final class Prefs {
    private static final String[] PICTURE = {"sharpness", "vibrance", "contrast", "shadows"};
    private final SharedPreferences p;

    Prefs(Context c) {
        p = c.getSharedPreferences("settings", Context.MODE_PRIVATE);
    }

    /** 0 = Auto, 1 = no pictures in between */
    int multiplier() {
        return p.getInt("multiplier", 2);
    }

    boolean halfRate() {
        return p.getBoolean("halfRate", false);
    }

    boolean showFps() {
        return p.getBoolean("showFps", true);
    }

    /** Sharpening, vibrance, contrast, brighter dark areas: 0..100 each */
    int[] picture() {
        final int[] v = new int[PICTURE.length];
        for (int i = 0; i < v.length; ++i) v[i] = Math.max(0, Math.min(100, p.getInt(PICTURE[i], 0)));
        return v;
    }

    void setPicture(int[] v) {
        final SharedPreferences.Editor e = p.edit();
        for (int i = 0; i < PICTURE.length; ++i) e.putInt(PICTURE[i], v[i]);
        e.apply();
    }

    boolean enhances() {
        for (int v : picture()) if (v > 0) return true;
        return false;
    }

    boolean turkish() {
        final String saved = p.getString("language", "");
        return saved.isEmpty() ? Locale.getDefault().getLanguage().equals("tr") : saved.equals("tr");
    }

    void setMultiplier(int v) {
        p.edit().putInt("multiplier", v).apply();
    }

    void setHalfRate(boolean v) {
        p.edit().putBoolean("halfRate", v).apply();
    }

    void setShowFps(boolean v) {
        p.edit().putBoolean("showFps", v).apply();
    }

    void setTurkish(boolean v) {
        p.edit().putString("language", v ? "tr" : "en").apply();
    }
}
