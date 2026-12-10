package android.view.animation;

import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.ViewGroup;

import java.util.Random;

public class LayoutAnimationController {
    public static final int ORDER_NORMAL = 0;
    public static final int ORDER_REVERSE = 1;
    public static final int ORDER_RANDOM = 2;

    public static class AnimationParameters {
        public int count;
        public int index;
    }

    private Animation mAnimation;
    private float mDelay = 0.5f;
    private int mOrder = ORDER_NORMAL;
    private Interpolator mInterpolator;
    private final Handler mHandler = new Handler(Looper.getMainLooper());

    public LayoutAnimationController(Animation animation) {
        mAnimation = animation;
    }

    public void setAnimation(Animation animation) {
        mAnimation = animation;
    }

    public Animation getAnimation() {
        return mAnimation;
    }

    public void setDelay(float delay) {
        mDelay = delay;
    }

    public float getDelay() {
        return mDelay;
    }

    public void setOrder(int order) {
        mOrder = order;
    }

    public int getOrder() {
        return mOrder;
    }

    public void setInterpolator(Interpolator interpolator) {
        mInterpolator = interpolator;
    }

    public void start(ViewGroup parent) {
        if (parent == null || mAnimation == null) return;
        int count = parent.getChildCount();
        final Random random = new Random();
        for (int i = 0; i < count; i++) {
            final View child = parent.getChildAt(i);
            int position = i;
            if (mOrder == ORDER_REVERSE) position = count - 1 - i;
            else if (mOrder == ORDER_RANDOM) position = random.nextInt(Math.max(1, count));
            float fraction = count <= 1 ? 0f : position / (float) (count - 1);
            if (mInterpolator != null) fraction = mInterpolator.getInterpolation(fraction);
            long delay = (long) (mDelay * mAnimation.getDuration() * fraction);
            mHandler.postDelayed(new Runnable() {
                @Override
                public void run() {
                    if (child != null) mAnimation.start(child);
                }
            }, delay);
        }
    }
}
