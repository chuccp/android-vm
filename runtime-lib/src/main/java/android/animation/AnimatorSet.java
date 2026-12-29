package android.animation;

import android.os.Handler;
import android.os.Looper;

import java.util.ArrayList;
import java.util.Collection;
import java.util.List;

/**
 * Guest AnimatorSet with the play/before/after/with dependency model.
 *
 * <p>Children are ordinary guest animators. Before/after constraints are
 * resolved into start offsets; the set itself supervises completion and
 * listener callbacks.
 */
public class AnimatorSet extends Animator {
    private static final int RULE_BEFORE = 0;
    private static final int RULE_WITH = 1;

    private static final class Rule {
        final Animator first;
        final Animator second;
        final int type;

        Rule(Animator first, Animator second, int type) {
            this.first = first;
            this.second = second;
            this.type = type;
        }
    }

    private final ArrayList<Animator> mChildren = new ArrayList<Animator>();
    private final ArrayList<Rule> mRules = new ArrayList<Rule>();
    private final ArrayList<AnimatorListener> mListeners =
            new ArrayList<AnimatorListener>();
    private TimeInterpolator mInterpolator;
    private boolean mDurationSet;
    private long mSetDuration;
    private Handler mTimer;
    private float mTimeScale = 1f;
    private long mCurrentPlayTime;
    private boolean mStarted;
    private boolean mRunning;
    private boolean mCanceled;
    private final Runnable mEndRunnable = new Runnable() {
        @Override
        public void run() {
            finish();
        }
    };

    public AnimatorSet() {
    }

    public static final class Builder {
        private final AnimatorSet mSet;
        private final Animator mCurrent;

        Builder(AnimatorSet set, Animator current) {
            mSet = set;
            mCurrent = current;
        }

        public Builder with(Animator anim) {
            mSet.addChild(anim);
            mSet.mRules.add(new Rule(mCurrent, anim, RULE_WITH));
            return this;
        }

        public Builder before(Animator anim) {
            mSet.addChild(anim);
            mSet.mRules.add(new Rule(mCurrent, anim, RULE_BEFORE));
            return this;
        }

        public Builder after(Animator anim) {
            mSet.addChild(anim);
            mSet.mRules.add(new Rule(anim, mCurrent, RULE_BEFORE));
            return this;
        }
    }

    private void applySetOptions(Animator animator) {
        if (animator == null) return;
        if (mDurationSet) animator.setDuration(mSetDuration);
        if (mInterpolator != null) animator.setInterpolator(mInterpolator);
    }

    private void addChild(Animator animator) {
        if (animator != null && !mChildren.contains(animator)) {
            mChildren.add(animator);
            applySetOptions(animator);
        }
    }

    public void playTogether(Animator... items) {
        if (items == null) return;
        for (int i = 0; i < items.length; i++) addChild(items[i]);
    }

    public void playSequentially(List<Animator> items) {
        if (items == null || items.isEmpty()) return;
        Animator previous = null;
        for (Animator current : items) {
            addChild(current);
            if (previous != null && current != null) {
                mRules.add(new Rule(previous, current, RULE_BEFORE));
            }
            if (current != null) previous = current;
        }
    }

    public void playTogether(Collection<Animator> items) {
        if (items == null) return;
        for (Animator item : items) addChild(item);
    }

    public void playSequentially(Animator... items) {
        if (items == null) return;
        Animator previous = null;
        for (int i = 0; i < items.length; i++) {
            Animator current = items[i];
            addChild(current);
            if (previous != null) {
                mRules.add(new Rule(previous, current, RULE_BEFORE));
            }
            previous = current;
        }
    }

    public Builder play(Animator animator) {
        addChild(animator);
        return new Builder(this, animator);
    }

    private static long durationOf(Animator animator) {
        if (animator == null) return 0L;
        long duration = animator.getDuration();
        if (duration < 0L) {
            duration = animator.getTotalDuration();
        }
        return Math.max(0L, duration);
    }

    private long[] computeStarts() {
        int count = mChildren.size();
        long[] starts = new long[count];
        long[] durations = new long[count];
        for (int i = 0; i < count; i++) {
            durations[i] = durationOf(mChildren.get(i));
        }
        for (int pass = 0; pass <= count; pass++) {
            boolean changed = false;
            for (int r = 0; r < mRules.size(); r++) {
                Rule rule = mRules.get(r);
                int first = mChildren.indexOf(rule.first);
                int second = mChildren.indexOf(rule.second);
                if (first < 0 || second < 0) continue;
                long required = starts[first]
                        + (rule.type == RULE_BEFORE ? durations[first] : 0L);
                if (starts[second] < required) {
                    starts[second] = required;
                    changed = true;
                }
            }
            if (!changed) break;
        }
        return starts;
    }

    private long computeTotal(long[] starts) {
        long total = 0L;
        for (int i = 0; i < mChildren.size(); i++) {
            long end = starts[i] + durationOf(mChildren.get(i));
            if (end > total) total = end;
        }
        return total;
    }

    private long scaledDurationFor(Animator child) {
        long duration = durationOf(child);
        float scale = mTimeScale > 0f ? mTimeScale : 1f;
        return (long) (duration / scale);
    }

    @Override
    public void start() {
        if (mRunning) return;
        mCanceled = false;
        mStarted = true;
        mRunning = true;
        mCurrentPlayTime = 0L;
        long[] starts = computeStarts();
        long finishDelay = 0L;
        notifyStart();
        for (int i = 0; i < mChildren.size(); i++) {
            Animator child = mChildren.get(i);
            if (child == null) continue;
            applySetOptions(child);
            child.setStartDelay(starts[i]);
            child.setTimeScale(mTimeScale);
            long childEnd = starts[i] + scaledDurationFor(child);
            if (childEnd > finishDelay) finishDelay = childEnd;
            child.start();
        }
        mTimer = new Handler(Looper.getMainLooper());
        if (finishDelay <= 0L) {
            mTimer.post(mEndRunnable);
        } else {
            mTimer.postDelayed(mEndRunnable, finishDelay + 4L);
        }
    }

    private void finish() {
        if (mTimer != null) {
            mTimer.removeCallbacks(mEndRunnable);
            mTimer = null;
        }
        if (!mRunning && !mStarted) return;
        mRunning = false;
        mStarted = false;
        if (!mCanceled) notifyEnd();
    }

    @Override
    public void cancel() {
        if (!mRunning && !mStarted) return;
        mCanceled = true;
        if (mTimer != null) {
            mTimer.removeCallbacks(mEndRunnable);
            mTimer = null;
        }
        for (int i = 0; i < mChildren.size(); i++) {
            Animator child = mChildren.get(i);
            if (child != null) child.cancel();
        }
        mRunning = false;
        mStarted = false;
        notifyCancel();
        notifyEnd();
    }

    @Override
    public void end() {
        if (mTimer != null) {
            mTimer.removeCallbacks(mEndRunnable);
            mTimer = null;
        }
        for (int i = 0; i < mChildren.size(); i++) {
            Animator child = mChildren.get(i);
            if (child != null) child.end();
        }
        if (mRunning || mStarted) {
            mRunning = false;
            mStarted = false;
            notifyEnd();
        }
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
    public long getTotalDuration() {
        return computeTotal(computeStarts());
    }

    @Override
    public long getDuration() {
        return getTotalDuration();
    }

    @Override
    public void setCurrentPlayTime(long playTime) {
        mCurrentPlayTime = Math.max(0L, playTime);
        long[] starts = computeStarts();
        for (int i = 0; i < mChildren.size(); i++) {
            Animator child = mChildren.get(i);
            if (child == null) continue;
            long childDuration = durationOf(child);
            long local = mCurrentPlayTime - starts[i];
            if (local < 0L) local = 0L;
            if (local > childDuration) local = childDuration;
            child.setCurrentPlayTime(local);
        }
    }

    @Override
    public long getCurrentPlayTime() {
        return mCurrentPlayTime;
    }

    @Override
    public void setTimeScale(float timeScale) {
        mTimeScale = Math.max(0.0001f, timeScale);
    }

    @Override
    public float getTimeScale() {
        return mTimeScale;
    }

    @Override
    public AnimatorSet setDuration(long duration) {
        mDurationSet = true;
        mSetDuration = Math.max(1L, duration);
        for (int i = 0; i < mChildren.size(); i++) {
            Animator child = mChildren.get(i);
            if (child != null) child.setDuration(mSetDuration);
        }
        return this;
    }

    @Override
    public void setInterpolator(TimeInterpolator value) {
        mInterpolator = value;
        for (int i = 0; i < mChildren.size(); i++) {
            Animator child = mChildren.get(i);
            if (child != null) child.setInterpolator(value);
        }
    }

    @Override
    public TimeInterpolator getInterpolator() {
        return mInterpolator;
    }

    @Override
    public void setTarget(Object target) {
        for (int i = 0; i < mChildren.size(); i++) {
            Animator child = mChildren.get(i);
            if (child != null) child.setTarget(target);
        }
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
    public void removeAllListeners() {
        mListeners.clear();
    }

    @Override
    public ArrayList<AnimatorListener> getListeners() {
        return new ArrayList<AnimatorListener>(mListeners);
    }

    private void notifyStart() {
        ArrayList<AnimatorListener> listeners =
                new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) {
            listeners.get(i).onAnimationStart(this);
        }
    }

    private void notifyEnd() {
        ArrayList<AnimatorListener> listeners =
                new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) {
            listeners.get(i).onAnimationEnd(this);
        }
    }

    private void notifyCancel() {
        ArrayList<AnimatorListener> listeners =
                new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) {
            listeners.get(i).onAnimationCancel(this);
        }
    }
}
