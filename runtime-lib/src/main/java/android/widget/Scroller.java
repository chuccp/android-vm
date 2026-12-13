package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.Scroller（lib owner）。
 *
 * <p>AOSP 公开面的滚动运动学：时间线插值 + 位置查询。androidx 的
 * ViewPager2 / RecyclerView（SnapHelper）构造时会持有它，缺类会让整条 inflate
 * 链以 NoClassDefFoundError 失败，界面只能退回兜底树。
 */
public class Scroller {

    private int mStartX;
    private int mStartY;
    private int mFinalX;
    private int mFinalY;
    private int mCurrX;
    private int mCurrY;
    private long mStartTime;
    private int mDuration;
    private boolean mFinished = true;
    private float mFriction = 1.0f;

    public Scroller(Context context) {
    }

    public Scroller(Context context, android.view.animation.Interpolator interpolator) {
    }

    public Scroller(Context context, android.view.animation.Interpolator interpolator,
                    boolean flywheel) {
    }

    // 减速插值：此前这里是纯线性（匀速），与直装差异很大。
    // 直装逐帧实测归一化位置 p(0.25)=0.65、p(0.5)=0.91、p(0.75)=0.99，
    // 对应"起步快、收尾缓"的减速曲线（线性会是 0.25/0.5/0.75）。
    // 指数取 3：p(0.25)=0.58、p(0.5)=0.88，与实测误差 ~0.05。
    private static float interpolate(float t) {
        if (t <= 0f) return 0f;
        if (t >= 1f) return 1f;
        final float inv = 1f - t;
        return 1f - inv * inv * inv;
    }
    public final void setFriction(float friction) {
        mFriction = friction;
    }

    public final boolean isFinished() {
        return mFinished;
    }

    public final void forceFinished(boolean finished) {
        mFinished = finished;
    }

    public final int getCurrX() {
        return mCurrX;
    }

    public final int getCurrY() {
        return mCurrY;
    }

    public final int getStartX() {
        return mStartX;
    }

    public final int getStartY() {
        return mStartY;
    }

    public final int getFinalX() {
        return mFinalX;
    }

    public final int getFinalY() {
        return mFinalY;
    }

    public final int getDuration() {
        return mDuration;
    }

    public void extendDuration(int extend) {
        mDuration += extend;
    }

    public void startScroll(int startX, int startY, int dx, int dy) {
        startScroll(startX, startY, dx, dy, 250);
    }

    public void startScroll(int startX, int startY, int dx, int dy, int duration) {
        mStartX = startX;
        mStartY = startY;
        mCurrX = startX;
        mCurrY = startY;
        mFinalX = startX + dx;
        mFinalY = startY + dy;
        mStartTime = System.currentTimeMillis();
        mDuration = duration <= 0 ? 1 : duration;
        mFinished = false;
    }

    public void fling(int startX, int startY, int velocityX, int velocityY,
                      int minX, int maxX, int minY, int maxY) {
        mStartX = startX;
        mStartY = startY;
        mCurrX = startX;
        mCurrY = startY;
        mFinalX = velocityX > 0 ? maxX : minX;
        mFinalY = velocityY > 0 ? maxY : minY;
        mStartTime = System.currentTimeMillis();
        mDuration = 400;
        mFinished = false;
    }

    public boolean computeScrollOffset() {
        if (mFinished) return false;
        long elapsed = System.currentTimeMillis() - mStartTime;
        if (elapsed >= mDuration) {
            mCurrX = mFinalX;
            mCurrY = mFinalY;
            mFinished = true;
            return true;
        }
        final float p = interpolate((float) elapsed / (float) mDuration);
        mCurrX = mStartX + Math.round((mFinalX - mStartX) * p);
        mCurrY = mStartY + Math.round((mFinalY - mStartY) * p);
        return true;
    }

    public void abortAnimation() {
        mCurrX = mFinalX;
        mCurrY = mFinalY;
        mFinished = true;
    }

    public int timePassed() {
        return (int) (System.currentTimeMillis() - mStartTime);
    }

    public boolean isScrollingInDirection(float xvel, float yvel) {
        return !mFinished && Math.signum(xvel) == Math.signum(mFinalX - mStartX)
                && Math.signum(yvel) == Math.signum(mFinalY - mStartY);
    }
}
