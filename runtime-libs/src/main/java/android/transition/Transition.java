package android.transition;

import android.animation.Animator;
import android.animation.TimeInterpolator;
import android.graphics.Rect;
import android.view.View;
import android.view.ViewGroup;

import java.util.ArrayList;
import java.util.List;

/** Transition configuration and listener surface shared by Scene consumers. */
public abstract class Transition implements Cloneable {
    public static final int MATCH_ID = 1;
    public static final int MATCH_ITEM_ID = 2;
    public static final int MATCH_NAME = 4;

    public abstract static class EpicenterCallback {
        public abstract Rect getEpicenter(Transition transition);
    }

    public interface TransitionListener {
        default void onTransitionStart(Transition transition) {}
        default void onTransitionEnd(Transition transition) {}
        default void onTransitionCancel(Transition transition) {}
        default void onTransitionPause(Transition transition) {}
        default void onTransitionResume(Transition transition) {}
    }

    protected final List<Integer> mTargetIds = new ArrayList<>();
    protected final List<String> mTargetNames = new ArrayList<>();
    protected final List<Class<?>> mTargetTypes = new ArrayList<>();
    protected final List<View> mTargets = new ArrayList<>();
    protected final List<Integer> mExcludedTargetIds = new ArrayList<>();
    protected final List<String> mExcludedTargetNames = new ArrayList<>();
    protected final List<Class<?>> mExcludedTargetTypes = new ArrayList<>();
    protected final List<View> mExcludedTargets = new ArrayList<>();
    private final List<TransitionListener> mListeners = new ArrayList<>();
    private long mDuration = -1;
    private long mStartDelay;
    private TimeInterpolator mInterpolator;
    private PathMotion mPathMotion;
    private EpicenterCallback mEpicenterCallback;
    private String mName;

    public Transition() {}

    public Transition addTarget(int targetId) {
        mTargetIds.add(targetId);
        return this;
    }

    public Transition addTarget(String targetName) {
        mTargetNames.add(targetName);
        return this;
    }

    public Transition addTarget(Class<?> targetType) {
        mTargetTypes.add(targetType);
        return this;
    }

    public Transition addTarget(View target) {
        mTargets.add(target);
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

    public Transition removeTarget(Class<?> targetType) {
        mTargetTypes.remove(targetType);
        return this;
    }

    public Transition removeTarget(View target) {
        mTargets.remove(target);
        return this;
    }

    public Transition excludeTarget(int targetId, boolean exclude) {
        setMembership(mExcludedTargetIds, targetId, exclude);
        return this;
    }

    public Transition excludeTarget(String targetName, boolean exclude) {
        setMembership(mExcludedTargetNames, targetName, exclude);
        return this;
    }

    public Transition excludeTarget(Class<?> type, boolean exclude) {
        setMembership(mExcludedTargetTypes, type, exclude);
        return this;
    }

    public Transition excludeTarget(View target, boolean exclude) {
        setMembership(mExcludedTargets, target, exclude);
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

    public Transition setInterpolator(TimeInterpolator interpolator) {
        mInterpolator = interpolator;
        return this;
    }

    public TimeInterpolator getInterpolator() {
        return mInterpolator;
    }

    public Transition setPathMotion(PathMotion pathMotion) {
        mPathMotion = pathMotion;
        return this;
    }

    public PathMotion getPathMotion() {
        return mPathMotion;
    }

    public void setEpicenterCallback(EpicenterCallback callback) {
        mEpicenterCallback = callback;
    }

    public EpicenterCallback getEpicenterCallback() {
        return mEpicenterCallback;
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

    public void setName(String name) {
        mName = name;
    }

    public String getName() {
        return mName;
    }

    public abstract void captureStartValues(TransitionValues transitionValues);

    public abstract void captureEndValues(TransitionValues transitionValues);

    public Animator createAnimator(ViewGroup sceneRoot,
                                   TransitionValues startValues,
                                   TransitionValues endValues) {
        return null;
    }

    public String[] getTransitionProperties() {
        return null;
    }

    public boolean isTransitionRequired(TransitionValues startValues,
                                        TransitionValues endValues) {
        return startValues != null || endValues != null;
    }

    protected void notifyListenersStart() {
        for (TransitionListener listener : new ArrayList<>(mListeners)) {
            listener.onTransitionStart(this);
        }
    }

    protected void notifyListenersEnd() {
        for (TransitionListener listener : new ArrayList<>(mListeners)) {
            listener.onTransitionEnd(this);
        }
    }

    protected void notifyListenersCancel() {
        for (TransitionListener listener : new ArrayList<>(mListeners)) {
            listener.onTransitionCancel(this);
        }
    }

    @Override
    public Transition clone() {
        try {
            return (Transition) super.clone();
        } catch (CloneNotSupportedException impossible) {
            throw new AssertionError(impossible);
        }
    }

    private static <T> void setMembership(List<T> values, T value,
                                           boolean include) {
        if (include) {
            if (!values.contains(value)) values.add(value);
        } else {
            values.remove(value);
        }
    }
}
