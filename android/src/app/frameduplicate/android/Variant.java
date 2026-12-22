package app.frameduplicate.android;

/** What differs between the released app and the test build (tests/emulator/variant has the other one). */
final class Variant {
    static final String API = "https://api.github.com/repos/puzapupbusiness-coder/FrameDuplicate/releases/latest";
    static final boolean TEST = false;

    static void log(String text) {
    }

    private Variant() {
    }
}
