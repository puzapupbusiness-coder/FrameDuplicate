package app.frameduplicate.android;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;

/** Two by two squares, magenta and green, that change places several times a second */
final class MarkerView extends View {
    static final int DP = 28;
    private static final int A = 0xFFFF00FF, B = 0xFF00FF00;
    private final Paint paint = new Paint();
    private boolean flip;

    MarkerView(Context c) {
        super(c);
    }

    @Override
    protected void onDraw(Canvas c) {
        final float w = getWidth() / 2f, h = getHeight() / 2f;
        for (int k = 0; k < 4; ++k) {
            final int x = k % 2, y = k / 2;
            paint.setColor((x + y) % 2 == 0 != flip ? A : B);
            c.drawRect(x * w, y * h, (x + 1) * w, (y + 1) * h, paint);
        }
        flip = !flip;
        postInvalidateDelayed(80);
    }

    /** `rgb`: colours in the middle of the four squares */
    static boolean matches(int[] rgb) {
        return close(rgb[0], rgb[3]) && close(rgb[1], rgb[2])
                && (is(rgb[0], A) && is(rgb[1], B) || is(rgb[0], B) && is(rgb[1], A));
    }

    private static boolean close(int a, int b) {
        return distance(a, b) < 60;
    }

    private static boolean is(int c, int want) {
        return distance(c, want) < 90;
    }

    private static int distance(int a, int b) {
        int d = 0;
        for (int s = 0; s <= 16; s += 8) d = Math.max(d, Math.abs((a >> s & 255) - (b >> s & 255)));
        return d;
    }
}
