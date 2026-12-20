package android.widget;

import android.content.Context;
import android.graphics.Canvas;
import android.util.AttributeSet;

/**
 * AOSP android.widget.EdgeEffect（lib owner）：滚动边界越界反馈的状态载体。
 * RecyclerView/ScrollView 在触摸滑动时调用 onPull/onRelease/onAbsorb；
 * 视觉发光由宿主的场景 overscroll 反馈绘制，这里保持完整状态机语义。
 */
public class EdgeEffect {
    private Context mContext;
    private int mColor = 0xFF000000;
    private float mDistance;
    private int mMaxHeight;

    public EdgeEffect(Context context) {
        mContext = context;
    }

    public EdgeEffect(Context context, AttributeSet attrs) {
        mContext = context;
    }

    public void setSize(int width, int height) {
        mMaxHeight = height;
    }

    public boolean isFinished() {
        return mDistance == 0.0f;
    }

    public void finish() {
        mDistance = 0.0f;
    }

    public void onPull(float deltaDistance) {
        onPull(deltaDistance, 0.5f);
    }

    public void onPull(float deltaDistance, float displacement) {
        mDistance = Math.max(0.0f, mDistance + deltaDistance);
    }

    public void onRelease() {
        mDistance = 0.0f;
    }

    public void onAbsorb(int velocity) {
        mDistance = 0.0f;
    }

    public void setColor(int color) {
        mColor = color;
    }

    public int getColor() {
        return mColor;
    }

    public int getMaxHeight() {
        return mMaxHeight;
    }

    /** AOSP EdgeEffect.getDistance：当前拉出距离（0..1）。 */
    public float getDistance() {
        return mDistance;
    }

    public boolean draw(Canvas canvas) {
        return false;
    }
}
