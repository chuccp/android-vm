package android.transition;

import android.animation.TimeInterpolator;

import java.util.ArrayList;
import java.util.List;

/** Ordered collection of transition configurations. */
public class TransitionSet extends Transition {
    public static final int ORDERING_TOGETHER = 0;
    public static final int ORDERING_SEQUENTIAL = 1;

    private final List<Transition> mTransitions = new ArrayList<>();
    private int mOrdering = ORDERING_TOGETHER;
    private long mDuration = -1;
    private long mStartDelay;
    private TimeInterpolator mInterpolator;

    public TransitionSet() {}

    public TransitionSet(android.content.Context context,
                         android.util.AttributeSet attrs) {}

    public TransitionSet addTransition(Transition transition) {
        if (transition != null && !mTransitions.contains(transition)) {
            mTransitions.add(transition);
        }
        return this;
    }

    public TransitionSet removeTransition(Transition transition) {
        mTransitions.remove(transition);
        return this;
    }

    public int getTransitionCount() {
        return mTransitions.size();
    }

    public Transition getTransitionAt(int index) {
        return mTransitions.get(index);
    }

    public TransitionSet setOrdering(int ordering) {
        if (ordering != ORDERING_TOGETHER
                && ordering != ORDERING_SEQUENTIAL) {
            throw new IllegalArgumentException("invalid ordering");
        }
        mOrdering = ordering;
        return this;
    }

    public int getOrdering() {
        return mOrdering;
    }

    @Override
    public TransitionSet setDuration(long duration) {
        mDuration = duration;
        return this;
    }

    @Override
    public long getDuration() {
        return mDuration;
    }

    @Override
    public TransitionSet setStartDelay(long startDelay) {
        mStartDelay = startDelay;
        return this;
    }

    @Override
    public long getStartDelay() {
        return mStartDelay;
    }

    @Override
    public TransitionSet setInterpolator(TimeInterpolator interpolator) {
        mInterpolator = interpolator;
        return this;
    }

    @Override
    public TimeInterpolator getInterpolator() {
        return mInterpolator;
    }

    @Override
    public TransitionSet addTarget(int targetId) {
        super.addTarget(targetId);
        return this;
    }

    @Override
    public TransitionSet addTarget(String targetName) {
        super.addTarget(targetName);
        return this;
    }

    @Override
    public TransitionSet addTarget(Class<?> targetType) {
        super.addTarget(targetType);
        return this;
    }

    @Override
    public TransitionSet addTarget(android.view.View target) {
        super.addTarget(target);
        return this;
    }

    @Override
    public void captureStartValues(TransitionValues transitionValues) {
        for (Transition transition : mTransitions) {
            transition.captureStartValues(transitionValues);
        }
    }

    @Override
    public void captureEndValues(TransitionValues transitionValues) {
        for (Transition transition : mTransitions) {
            transition.captureEndValues(transitionValues);
        }
    }
}
