package android.graphics.drawable.shapes;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;

public class RectShape extends Shape {
    private final RectF mRect = new RectF();

    protected final RectF rect() {
        return mRect;
    }

    @Override
    protected void onResize(float width, float height) {
        mRect.set(0, 0, width, height);
    }

    @Override
    public void draw(Canvas canvas, Paint paint) {
        if (mRect.width() > 0 && mRect.height() > 0) {
            canvas.drawRect(mRect, paint);
        }
    }
}
