package android.transition;

import android.view.View;

import java.util.ArrayList;

/** Base class for scene transitions. */
public abstract class Transition {
    private String mName;
    private long mDuration = -1;
    private long mStartDelay = -1;
    private android.animation.TimeInterpolator mInterpolator;

    protected ArrayList<Integer> mTargetIds = new ArrayList<Integer>();
    protected ArrayList<String> mTargetNames = new ArrayList<String>();
    protected ArrayList<Class> mTargetTypes = new ArrayList<Class>();
    protected ArrayList<View> mTargets = new ArrayList<View>();
    protected ArrayList<Integer> mExcludedTargetIds = new ArrayList<Integer>();
    protected ArrayList<String> mExcludedTargetNames = new ArrayList<String>();
    protected ArrayList<Class> mExcludedTargetTypes = new ArrayList<Class>();
    protected ArrayList<View> mExcludedTargets = new ArrayList<View>();
    private final ArrayList<TransitionListener> mListeners =
            new ArrayList<TransitionListener>();

    public Transition() {
    }

    public Transition addTarget(int targetId) {
        if (!mTargetIds.contains(targetId)) mTargetIds.add(targetId);
        return this;
    }

    public Transition addTarget(String targetName) {
        if (targetName != null && !mTargetNames.contains(targetName)) {
            mTargetNames.add(targetName);
        }
        return this;
    }

    public Transition addTarget(Class targetType) {
        if (targetType != null && !mTargetTypes.contains(targetType)) {
            mTargetTypes.add(targetType);
        }
        return this;
    }

    public Transition addTarget(View target) {
        if (target != null && !mTargets.contains(target)) mTargets.add(target);
        return this;
    }

    public Transition removeTarget(int targetId) {
        mTargetIds.remove(Integer.valueOf(targetId));
        return this;
    }

    public Transition removeTarget(String targetName) {
        mTargetNames.remove(targetName);
        return this;
    }

    public Transition removeTarget(Class targetType) {
        mTargetTypes.remove(targetType);
        return this;
    }

    public Transition removeTarget(View target) {
        mTargets.remove(target);
        return this;
    }

    public Transition excludeTarget(int targetId, boolean exclude) {
        if (exclude) {
            if (!mExcludedTargetIds.contains(targetId)) mExcludedTargetIds.add(targetId);
        } else {
            mExcludedTargetIds.remove(Integer.valueOf(targetId));
        }
        return this;
    }

    public Transition excludeTarget(String targetName, boolean exclude) {
        if (exclude) {
            if (targetName != null && !mExcludedTargetNames.contains(targetName)) {
                mExcludedTargetNames.add(targetName);
            }
        } else {
            mExcludedTargetNames.remove(targetName);
        }
        return this;
    }

    public Transition excludeTarget(Class targetType, boolean exclude) {
        if (exclude) {
            if (targetType != null && !mExcludedTargetTypes.contains(targetType)) {
                mExcludedTargetTypes.add(targetType);
            }
        } else {
            mExcludedTargetTypes.remove(targetType);
        }
        return this;
    }

    public Transition excludeTarget(View target, boolean exclude) {
        if (exclude) {
            if (target != null && !mExcludedTargets.contains(target)) {
                mExcludedTargets.add(target);
            }
        } else {
            mExcludedTargets.remove(target);
        }
        return this;
    }

    public Transition setDuration(long duration) {
        mDuration = duration;
        return this;
    }

    public long getDuration() {
        return mDuration;
    }

    public Transition setStartDelay(long startDelay) {
        mStartDelay = startDelay;
        return this;
    }

    public long getStartDelay() {
        return mStartDelay;
    }

    public Transition setInterpolator(android.animation.TimeInterpolator interpolator) {
        mInterpolator = interpolator;
        return this;
    }

    public android.animation.TimeInterpolator getInterpolator() {
        return mInterpolator;
    }

    public Transition setMatchOrder(int... matches) {
        return this;
    }

    public Transition addListener(TransitionListener listener) {
        if (listener != null && !mListeners.contains(listener)) {
            mListeners.add(listener);
        }
        return this;
    }

    public Transition removeListener(TransitionListener listener) {
        mListeners.remove(listener);
        return this;
    }

    public Transition clone() {
        try {
            return (Transition) super.clone();
        } catch (CloneNotSupportedException e) {
            throw new AssertionError(e);
        }
    }

    public abstract void captureStartValues(TransitionValues transitionValues);

    public abstract void captureEndValues(TransitionValues transitionValues);

    protected void notifyListenersStart() {
        for (TransitionListener listener : SnapshotListeners()) {
            listener.onTransitionStart(this);
        }
    }

    protected void notifyListenersEnd() {
        for (TransitionListener listener : SnapshotListeners()) {
            listener.onTransitionEnd(this);
        }
    }

    protected void notifyListenersCancel() {
        for (TransitionListener listener : SnapshotListeners()) {
            listener.onTransitionCancel(this);
        }
    }

    protected void notifyListenersPause() {
        for (TransitionListener listener : SnapshotListeners()) {
            listener.onTransitionPause(this);
        }
    }

    protected void notifyListenersResume() {
        for (TransitionListener listener : SnapshotListeners()) {
            listener.onTransitionResume(this);
        }
    }

    private ArrayList<TransitionListener> SnapshotListeners() {
        return new ArrayList<TransitionListener>(mListeners);
    }

    /** Listener for transition lifecycle events. */
    public interface TransitionListener {
        void onTransitionStart(Transition transition);

        void onTransitionEnd(Transition transition);

        void onTransitionCancel(Transition transition);

        void onTransitionPause(Transition transition);

        void onTransitionResume(Transition transition);
    }

    public class EpicenterCallback {


        public EpicenterCallback() {
        }

        public android.graphics.Rect onGetEpicenter(android.transition.Transition a0) {
            return null;
        }
    }
}