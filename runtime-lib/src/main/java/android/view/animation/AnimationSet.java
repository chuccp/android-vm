package android.view.animation;

import android.view.View;

import java.util.ArrayList;

/** A group of tween animations applied to the same View. */
public class AnimationSet extends Animation {
    private final ArrayList<Animation> mAnimations = new ArrayList<Animation>();

    public AnimationSet() {
    }

    public void addAnimation(Animation animation) {
        if (animation != null && !mAnimations.contains(animation)) {
            mAnimations.add(animation);
        }
    }

    public ArrayList<Animation> getAnimations() {
        return new ArrayList<Animation>(mAnimations);
    }

    @Override
    protected void applyToView(View view, float interpolatedTime) {
        float elapsed = getDuration() * interpolatedTime;
        for (int i = 0; i < mAnimations.size(); i++) {
            Animation child = mAnimations.get(i);
            if (child == null) continue;
            long duration = Math.max(1L, child.getDuration());
            long local = (long) elapsed - child.getStartOffset();
            if (local < 0L) local = 0L;
            float fraction = local >= duration ? 1f : local / (float) duration;
            child.applyFractionToView(view, fraction);
        }
    }
}
