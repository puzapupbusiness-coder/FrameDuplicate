package app.frameduplicate.android;

import android.util.Log;

/** Test build only: says what happens, and takes updates from another address */
final class Variant {
    static String API = "http://10.0.2.2:8124/none";
    static final boolean TEST = true;

    static void log(String text) {
        Log.i("FDTEST", text);
    }

    private Variant() {
    }
}
