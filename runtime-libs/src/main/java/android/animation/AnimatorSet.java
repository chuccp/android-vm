package android.animation;

import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

import java.util.ArrayList;
import java.util.IdentityHashMap;

/**
 * Animation scheduler with together/sequential modes and Builder dependencies.
 *
 * Start offsets are computed from the dependency graph. Child animators keep
 * their own repeat/interpolator semantics, while AnimatorSet supplies global
 * time scale, seeking and total duration.
 */
public class AnimatorSet extends Animator {
    public static final int ORDERING_TOGETHER = 0;
    public static final int ORDERING_SEQUENTIALLY = 1;

    private final ArrayList<Animator> mChildren = new ArrayList<Animator>();
    private final IdentityHashMap<Animator, ArrayList<Animator>> mBefore =
            new IdentityHashMap<Animator, ArrayList<Animator>>();
    private final ArrayList<AnimatorListener> mListeners =
            new ArrayList<AnimatorListener>();
    private final ArrayList<Runnable> mPendingStarts = new ArrayList<Runnable>();
    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private boolean mTogether = true;
    private boolean mRunning;
    private boolean mStarted;
    private int mFinishedChildren;
    private Object mTarget;
    private long mStartDelay;
    private long mStartTime;
    private long mSeekTime;
    private float mTimeScale = 1f;

    private final AnimatorListener mChildEndListener = new AnimatorListenerAdapter() {
        @Override
        public void onAnimationEnd(Animator animation) {
            mFinishedChildren++;
            if (mRunning && mFinishedChildren >= mChildren.size()) finish();
        }
    };

    public AnimatorSet() {
    }

    public void playTogether(Animator... items) {
        mTogether = true;
        addChildren(items);
    }

    public void playSequentially(Animator... items) {
        mTogether = false;
        addChildren(items);
        Animator previous = null;
        if (items != null) {
            for (int i = 0; i < items.length; i++) {
                if (items[i] == null) continue;
                if (previous != null) addEdge(previous, items[i]);
                previous = items[i];
            }
        }
    }

    public Builder play(Animator animator) {
        ensureChild(animator);
        return new Builder(animator);
    }

    public void setOrdering(int ordering) {
        mTogether = ordering != ORDERING_SEQUENTIALLY;
    }

    void addChild(Animator animator) {
        ensureChild(animator);
    }

    void addEdge(Animator before, Animator after) {
        if (before == null || after == null || before == after) return;
        ensureChild(before);
        ensureChild(after);
        ArrayList<Animator> edges = mBefore.get(after);
        if (edges == null) {
            edges = new ArrayList<Animator>();
            mBefore.put(after, edges);
        }
        if (!edges.contains(before)) edges.add(before);
    }

    @Override
    public void start() {
        if (mRunning || mChildren.isEmpty()) return;
        mRunning = true;
        mStarted = true;
        mFinishedChildren = 0;
        clearPendingStarts();
        mStartTime = SystemClock.uptimeMillis();
        notifyStart();
        IdentityHashMap<Animator, Long> offsets = computeOffsets();
        long startDelay = Math.max(0L, mStartDelay);
        for (int i = 0; i < mChildren.size(); i++) {
            final Animator child = mChildren.get(i);
            Long childOffset = offsets.get(child);
            long delay = startDelay + (childOffset == null ? 0L : childOffset);
            delay = (long) (delay / mTimeScale);
            child.setTimeScale(mTimeScale);
            if (mTarget != null) child.setTarget(mTarget);
            child.removeListener(mChildEndListener);
            child.addListener(mChildEndListener);
            if (delay <= 0L) child.start();
            else {
                Runnable startChild = child::start;
                mPendingStarts.add(startChild);
                mHandler.postDelayed(startChild, delay);
            }
        }
    }

    @Override
    public void cancel() {
        if (!mRunning && !mStarted) return;
        boolean wasRunning = mRunning;
        mRunning = false;
        mStarted = false;
        clearPendingStarts();
        for (int i = 0; i < mChildren.size(); i++) {
            mChildren.get(i).cancel();
        }
        if (wasRunning) notifyCancel();
        notifyEnd();
    }

    @Override
    public void end() {
        if (!mStarted) return;
        clearPendingStarts();
        for (int i = 0; i < mChildren.size(); i++) mChildren.get(i).end();
        mRunning = false;
        mStarted = false;
        notifyEnd();
    }

    @Override
    public boolean isRunning() {
        return mRunning;
    }

    @Override
    public boolean isStarted() {
        return mStarted;
    }

    @Override
    public void setTarget(Object target) {
        mTarget = target;
        for (int i = 0; i < mChildren.size(); i++) mChildren.get(i).setTarget(target);
    }

    @Override
    public void setStartDelay(long startDelay) {
        mStartDelay = Math.max(0L, startDelay);
    }

    @Override
    public long getStartDelay() {
        return mStartDelay;
    }

    @Override
    public long getDuration() {
        return getTotalDuration();
    }

    @Override
    public long getTotalDuration() {
        IdentityHashMap<Animator, Long> offsets = computeOffsets();
        long total = 0L;
        for (int i = 0; i < mChildren.size(); i++) {
            Animator child = mChildren.get(i);
            Long offset = offsets.get(child);
            long duration = child.getTotalDuration();
            if (duration < 0) return -1;
            total = Math.max(total, (offset == null ? 0 : offset) + duration);
        }
        return total + mStartDelay;
    }

    @Override
    public void setCurrentPlayTime(long playTime) {
        if (mRunning) {
            mRunning = false;
            clearPendingStarts();
            for (int i = 0; i < mChildren.size(); i++) mChildren.get(i).cancel();
        }
        mSeekTime = Math.max(0L, playTime);
        IdentityHashMap<Animator, Long> offsets = computeOffsets();
        for (int i = 0; i < mChildren.size(); i++) {
            Animator child = mChildren.get(i);
            long offset = offsets.get(child) == null ? 0L : offsets.get(child);
            long local = Math.max(0L, mSeekTime - mStartDelay - offset);
            child.setCurrentPlayTime(local);
        }
    }

    @Override
    public long getCurrentPlayTime() {
        if (!mRunning) return mSeekTime;
        return (long) ((SystemClock.uptimeMillis() - mStartTime) * mTimeScale);
    }

    @Override
    public void setTimeScale(float timeScale) {
        mTimeScale = Math.max(0.0001f, timeScale);
        for (int i = 0; i < mChildren.size(); i++) mChildren.get(i).setTimeScale(mTimeScale);
    }

    @Override
    public float getTimeScale() {
        return mTimeScale;
    }

    @Override
    public void addListener(AnimatorListener listener) {
        if (listener != null && !mListeners.contains(listener)) mListeners.add(listener);
    }

    @Override
    public void removeListener(AnimatorListener listener) {
        mListeners.remove(listener);
    }

    @Override
    public ArrayList<AnimatorListener> getListeners() {
        return new ArrayList<AnimatorListener>(mListeners);
    }

    private void ensureChild(Animator animator) {
        if (animator != null && !mChildren.contains(animator)) mChildren.add(animator);
    }

    private void clearPendingStarts() {
        for (int i = 0; i < mPendingStarts.size(); i++) {
            mHandler.removeCallbacks(mPendingStarts.get(i));
        }
        mPendingStarts.clear();
    }

    private void addChildren(Animator... items) {
        if (items == null) return;
        for (int i = 0; i < items.length; i++) ensureChild(items[i]);
    }

    private IdentityHashMap<Animator, Long> computeOffsets() {
        IdentityHashMap<Animator, Long> offsets = new IdentityHashMap<Animator, Long>();
        for (int i = 0; i < mChildren.size(); i++) {
            computeStart(mChildren.get(i), offsets, new IdentityHashMap<Animator, Boolean>());
        }
        return offsets;
    }

    private long computeStart(Animator animator, IdentityHashMap<Animator, Long> offsets,
                              IdentityHashMap<Animator, Boolean> visiting) {
        Long cached = offsets.get(animator);
        if (cached != null) return cached;
        if (visiting.put(animator, Boolean.TRUE) != null) {
            throw new IllegalStateException("AnimatorSet dependency cycle");
        }
        long start = 0L;
        ArrayList<Animator> dependencies = mBefore.get(animator);
        if (dependencies != null) {
            for (int i = 0; i < dependencies.size(); i++) {
                Animator dependency = dependencies.get(i);
                long dependencyStart = computeStart(dependency, offsets, visiting);
                long dependencyDuration = dependency.getTotalDuration();
                if (dependencyDuration < 0) {
                    start = Math.max(start, dependencyStart);
                } else {
                    start = Math.max(start, dependencyStart + dependencyDuration);
                }
            }
        }
        visiting.remove(animator);
        offsets.put(animator, start);
        return start;
    }

    private void finish() {
        if (!mRunning) return;
        mRunning = false;
        mStarted = false;
        notifyEnd();
    }

    private void notifyStart() {
        ArrayList<AnimatorListener> listeners =
                new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) listeners.get(i).onAnimationStart(this);
    }

    private void notifyCancel() {
        ArrayList<AnimatorListener> listeners =
                new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) listeners.get(i).onAnimationCancel(this);
    }

    private void notifyEnd() {
        ArrayList<AnimatorListener> listeners =
                new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) listeners.get(i).onAnimationEnd(this);
    }

    public class Builder {
        private final Animator mBuilderAnimator;

        Builder(Animator animator) {
            mBuilderAnimator = animator;
        }

        public Builder with(Animator animator) {
            ensureChild(animator);
            return this;
        }

        public Builder before(Animator animator) {
            addEdge(mBuilderAnimator, animator);
            return this;
        }

        public Builder after(Animator animator) {
            addEdge(animator, mBuilderAnimator);
            return this;
        }
    }
}
