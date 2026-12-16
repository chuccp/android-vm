package android.transition;

import java.util.ArrayList;

/** A transition composed of one or more child transitions. */
public class TransitionSet extends Transition {
    public static final int ORDERING_TOGETHER = 0;
    public static final int ORDERING_SEQUENTIAL = 1;

    private final ArrayList<Transition> mTransitions = new ArrayList<Transition>();
    private int mOrdering = ORDERING_TOGETHER;
    private long mDuration = -1;

    public TransitionSet() {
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
    public TransitionSet addTarget(Class targetType) {
        super.addTarget(targetType);
        return this;
    }

    @Override
    public TransitionSet addTarget(android.view.View target) {
        super.addTarget(target);
        return this;
    }

    @Override
    public TransitionSet removeTarget(int targetId) {
        super.removeTarget(targetId);
        return this;
    }

    @Override
    public TransitionSet removeTarget(String targetName) {
        super.removeTarget(targetName);
        return this;
    }

    @Override
    public TransitionSet removeTarget(Class targetType) {
        super.removeTarget(targetType);
        return this;
    }

    @Override
    public TransitionSet removeTarget(android.view.View target) {
        super.removeTarget(target);
        return this;
    }

    @Override
    public TransitionSet addListener(TransitionListener listener) {
        super.addListener(listener);
        return this;
    }

    @Override
    public TransitionSet removeListener(TransitionListener listener) {
        super.removeListener(listener);
        return this;
    }

    @Override
    public TransitionSet setStartDelay(long startDelay) {
        super.setStartDelay(startDelay);
        return this;
    }

    @Override
    public TransitionSet setInterpolator(android.animation.TimeInterpolator interpolator) {
        super.setInterpolator(interpolator);
        return this;
    }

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
        return mDuration >= 0 ? mDuration : super.getDuration();
    }

    @Override
    public void captureStartValues(TransitionValues transitionValues) {
    }

    @Override
    public void captureEndValues(TransitionValues transitionValues) {
    }
}