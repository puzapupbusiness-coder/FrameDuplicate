package app.frameduplicate.android;

import android.content.Context;
import android.content.SharedPreferences;

import java.util.Locale;

/** The user's choices */
final class Prefs {
    private final SharedPreferences p;

    Prefs(Context c) {
        p = c.getSharedPreferences("settings", Context.MODE_PRIVATE);
    }

    /** 0 = Auto */
    int multiplier() {
        return p.getInt("multiplier", 2);
    }

    boolean halfRate() {
        return p.getBoolean("halfRate", false);
    }

    boolean showFps() {
        return p.getBoolean("showFps", true);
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
