package android.graphics.drawable.shapes;

import android.graphics.Canvas;
import android.graphics.Paint;

/** Framework OvalShape surface. */
public class OvalShape extends RectShape {
    @Override
    public void draw(Canvas canvas, Paint paint) {
        if (rect().width() > 0 && rect().height() > 0) {
            canvas.drawOval(rect(), paint);
        }
    }
}
