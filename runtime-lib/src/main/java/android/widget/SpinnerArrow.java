package android.widget;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.view.View;

/**
 * Material Spinner 默认下拉指示三角。类名不落在宿主平台控件物化集合内，
 * 因而按普通 guest 视图走 Canvas 显示列表投影，与 AOSP 上背景 drawable
 * 的视觉一致（宿主物化的 Spinner 容器本身不采集 onDraw）。
 */
final class SpinnerArrow extends View {

    private final Paint mPaint = new Paint();

    SpinnerArrow(Context context) {
        super(context);
        mPaint.setColor(0xFF666666);
        mPaint.setStyle(Paint.Style.FILL);
        mPaint.setAntiAlias(true);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        final float w = getWidth();
        final float h = getHeight();
        if (w <= 0f || h <= 0f) return;
        Path path = new Path();
        path.moveTo(0f, 0f);
        path.lineTo(w, 0f);
        path.lineTo(w * 0.5f, h);
        path.close();
        canvas.drawPath(path, mPaint);
    }
}
