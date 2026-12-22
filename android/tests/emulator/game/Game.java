package fdtest;

import android.app.Activity;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.os.Bundle;
import android.util.Log;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import java.util.Random;

/** A textured picture that slides sideways at about 30 FPS under a fixed cross, full screen */
public final class Game extends Activity {
    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        getWindow().setDecorFitsSystemWindows(false);
        setContentView(new Scene(this));
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        if (!focus) return;
        final WindowInsetsController c = getWindow().getInsetsController();
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        c.hide(WindowInsets.Type.systemBars());
    }

    private static final class Scene extends View {
        private final Bitmap world = Bitmap.createBitmap(1024, 512, Bitmap.Config.ARGB_8888);
        private final Paint paint = new Paint();
        private int n;

        Scene(Context c) {
            super(c);
            final Random r = new Random(7);
            final Canvas k = new Canvas(world);
            k.drawColor(0xFF305030);
            for (int i = 0; i < 700; ++i) {
                paint.setColor(Color.rgb(r.nextInt(256), r.nextInt(256), r.nextInt(256)));
                // twice, one picture width apart: the picture repeats without a seam
                final float x = r.nextInt(1024), y = r.nextInt(512), s = 6 + r.nextInt(40);
                k.drawRect(x, y, x + s, y + s, paint);
                k.drawRect(x - 1024, y, x - 1024 + s, y + s, paint);
            }
        }

        @Override
        protected void onDraw(Canvas c) {
            final float scale = getHeight() / 512f;
            c.save();
            c.scale(scale, scale);
            for (float x = -(n * 6 % 1024); x < getWidth() / scale; x += 1024) c.drawBitmap(world, x, 0, null);
            c.restore();
            paint.setColor(Color.WHITE);
            final float x = getWidth() / 2f, y = getHeight() / 2f;
            c.drawRect(x - 30, y - 3, x + 30, y + 3, paint);
            c.drawRect(x - 3, y - 30, x + 3, y + 30, paint);
            ++n;
            postInvalidateDelayed(30);
        }

        @Override
        public boolean onTouchEvent(MotionEvent e) {
            if (e.getAction() == MotionEvent.ACTION_DOWN) Log.i("FDTEST", "game touched " + (int) e.getX() + " " + (int) e.getY());
            return true;
        }
    }
}
