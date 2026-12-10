package android.animation;

/**
 * Layout transition configuration retained for ViewGroup integrations.
 */
public class LayoutTransition {
    public static final int CHANGE_APPEARING = 0;
    public static final int CHANGE_DISAPPEARING = 1;
    public static final int CHANGING = 2;
    public static final int APPEARING = 3;
    public static final int DISAPPEARING = 4;

    public interface TransitionListener {
        void startTransition(LayoutTransition transition, android.view.ViewGroup parent,
                             android.view.View view, int transitionType);
        void endTransition(LayoutTransition transition, android.view.ViewGroup parent,
                           android.view.View view, int transitionType);
    }

    private final Animator[] mAnimators = new Animator[5];
    private final long[] mDurations = {300L, 300L, 300L, 300L, 300L};
    private final long[] mStartDelays = new long[5];
    private final TimeInterpolator[] mInterpolators = new TimeInterpolator[5];
    private final java.util.ArrayList<TransitionListener> mListeners =
            new java.util.ArrayList<TransitionListener>();
    private boolean mEnabled = true;

    public LayoutTransition() {
    }

    public void setAnimator(int transitionType, Animator animator) {
        if (transitionType >= 0 && transitionType < mAnimators.length) {
            mAnimators[transitionType] = animator;
        }
    }

    public Animator getAnimator(int transitionType) {
        return transitionType >= 0 && transitionType < mAnimators.length
                ? mAnimators[transitionType] : null;
    }

    public void setDuration(long duration) {
        for (int i = 0; i < mDurations.length; i++) mDurations[i] = duration;
    }

    public void setDuration(int transitionType, long duration) {
        if (transitionType >= 0 && transitionType < mDurations.length) {
            mDurations[transitionType] = duration;
        }
    }

    public long getDuration(int transitionType) {
        return transitionType >= 0 && transitionType < mDurations.length
                ? mDurations[transitionType] : 0L;
    }

    public void setStartDelay(int transitionType, long delay) {
        if (transitionType >= 0 && transitionType < mStartDelays.length) {
            mStartDelays[transitionType] = delay;
        }
    }

    public long getStartDelay(int transitionType) {
        return transitionType >= 0 && transitionType < mStartDelays.length
                ? mStartDelays[transitionType] : 0L;
    }

    public void setInterpolator(int transitionType, TimeInterpolator interpolator) {
        if (transitionType >= 0 && transitionType < mInterpolators.length) {
            mInterpolators[transitionType] = interpolator;
        }
    }

    public TimeInterpolator getInterpolator(int transitionType) {
        return transitionType >= 0 && transitionType < mInterpolators.length
                ? mInterpolators[transitionType] : null;
    }

    public void setDuration(long duration, int transitionType) {
        setDuration(transitionType, duration);
    }

    public void enableTransitionType(int transitionType) {
        // Transition types are enabled by default.
    }

    public void disableTransitionType(int transitionType) {
        // Kept as an explicit API surface.
    }

    public boolean isTransitionTypeEnabled(int transitionType) {
        return mEnabled;
    }

    public void addTransitionListener(TransitionListener listener) {
        if (listener != null && !mListeners.contains(listener)) mListeners.add(listener);
    }

    public void removeTransitionListener(TransitionListener listener) {
        mListeners.remove(listener);
    }

    public boolean isRunning() {
        return false;
    }
}
