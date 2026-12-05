package android.view.animation;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

import java.util.ArrayList;

public class AnimationSet extends Animation {
    private final ArrayList<Animation> mAnimations = new ArrayList<Animation>();
    private boolean mShareInterpolator = true;

    public AnimationSet(Context context, AttributeSet attrs) {
        this(true);
    }

    public AnimationSet(boolean shareInterpolator) {
        mShareInterpolator = shareInterpolator;
    }

    public void addAnimation(Animation a) {
        if (a != null) mAnimations.add(a);
    }

    public int getAnimationsCount() {
        return mAnimations.size();
    }

    public void setDuration(long durationMillis) {
        super.setDuration(durationMillis);
    }

    @Override
    public void initialize(int width, int height, int parentWidth, int parentHeight) {
        super.initialize(width, height, parentWidth, parentHeight);
        for (int i = 0; i < mAnimations.size(); i++) {
            mAnimations.get(i).initialize(width, height, parentWidth, parentHeight);
        }
    }

    @Override
    protected void applyToView(View view, float t) {
        long total = Math.max(1L, mDuration);
        for (int i = 0; i < mAnimations.size(); i++) {
            Animation child = mAnimations.get(i);
            float local = (t * total - child.mStartOffset) / Math.max(1L, child.mDuration);
            local = Math.max(0f, Math.min(1f, local));
            Interpolator interpolator =
                    mShareInterpolator && mInterpolator != null ? mInterpolator
                            : child.mInterpolator;
            float animated = interpolator != null
                    ? interpolator.getInterpolation(local) : local;
            child.applyToView(view, animated);
        }
    }
}
