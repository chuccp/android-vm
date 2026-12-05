package android.animation;

import java.util.ArrayList;

/**
 * Runs child animators together or one after another.
 */
public class AnimatorSet extends Animator {
    public static final int ORDERING_TOGETHER = 0;
    public static final int ORDERING_SEQUENTIALLY = 1;
    private final ArrayList<Animator> mChildren = new ArrayList<Animator>();
    private final ArrayList<AnimatorListener> mListeners =
            new ArrayList<AnimatorListener>();
    private boolean mTogether = true;
    private boolean mRunning;
    private int mNextChild;
    private int mFinishedChildren;
    private Object mTarget;

    public AnimatorSet() {
    }

    public void playTogether(Animator... items) {
        playTogetherInternal(items);
    }

    public void playSequentially(Animator... items) {
        playSequentiallyInternal(items);
    }

    public Builder play(Animator animator) {
        mChildren.add(animator);
        return new Builder(animator);
    }

    public void setOrdering(int ordering) {
        mTogether = ordering != ORDERING_SEQUENTIALLY;
    }

    void addChild(Animator animator) {
        if (animator != null) mChildren.add(animator);
    }

    @Override
    public void start() {
        if (mRunning || mChildren.isEmpty()) {
            return;
        }
        mRunning = true;
        mNextChild = 0;
        mFinishedChildren = 0;
        notifyStart();
        if (mTogether) {
            waitForTogether();
            for (int i = 0; i < mChildren.size(); i++) {
                Animator child = mChildren.get(i);
                if (mTarget != null) child.setTarget(mTarget);
                child.start();
            }
        } else {
            startNextSequential();
        }
    }

    @Override
    public void cancel() {
        if (!mRunning) {
            return;
        }
        mRunning = false;
        for (int i = 0; i < mChildren.size(); i++) {
            mChildren.get(i).cancel();
        }
        notifyCancel();
        notifyEnd();
    }

    @Override
    public void end() {
        if (!mRunning) {
            return;
        }
        for (int i = 0; i < mChildren.size(); i++) {
            mChildren.get(i).end();
        }
        mRunning = false;
        notifyEnd();
    }

    @Override
    public boolean isRunning() {
        return mRunning;
    }

    @Override
    public boolean isStarted() {
        return mRunning;
    }

    @Override
    public void setTarget(Object target) {
        mTarget = target;
        for (int i = 0; i < mChildren.size(); i++) {
            mChildren.get(i).setTarget(target);
        }
    }

    @Override
    public void addListener(AnimatorListener listener) {
        if (listener != null && !mListeners.contains(listener)) {
            mListeners.add(listener);
        }
    }

    @Override
    public void removeListener(AnimatorListener listener) {
        mListeners.remove(listener);
    }

    private void playTogetherInternal(Animator... items) {
        mTogether = true;
        addChildren(items);
    }

    private void playSequentiallyInternal(Animator... items) {
        mTogether = false;
        addChildren(items);
    }

    private void addChildren(Animator... items) {
        if (items == null) return;
        for (int i = 0; i < items.length; i++) {
            if (items[i] != null) mChildren.add(items[i]);
        }
    }

    private void startNextSequential() {
        if (!mRunning || mNextChild >= mChildren.size()) {
            finish();
            return;
        }
        final Animator child = mChildren.get(mNextChild++);
        if (mTarget != null) child.setTarget(mTarget);
        child.addListener(new AnimatorListenerAdapter() {
            @Override
            public void onAnimationEnd(Animator animation) {
                if (mRunning) startNextSequential();
            }
        });
        child.start();
    }

    private void waitForTogether() {
        final int expected = mChildren.size();
        for (int i = 0; i < expected; i++) {
            mChildren.get(i).addListener(new AnimatorListenerAdapter() {
                @Override
                public void onAnimationEnd(Animator animation) {
                    mFinishedChildren++;
                    if (mFinishedChildren >= expected) finish();
                }
            });
        }
    }

    private void finish() {
        if (!mRunning) return;
        mRunning = false;
        notifyEnd();
    }

    private void notifyStart() {
        ArrayList<AnimatorListener> listeners =
                new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) {
            listeners.get(i).onAnimationStart(this);
        }
    }

    private void notifyCancel() {
        ArrayList<AnimatorListener> listeners =
                new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) {
            listeners.get(i).onAnimationCancel(this);
        }
    }

    private void notifyEnd() {
        ArrayList<AnimatorListener> listeners =
                new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) {
            listeners.get(i).onAnimationEnd(this);
        }
    }

    public class Builder {
        private final Animator mBuilderAnimator;

        Builder(Animator animator) {
            mBuilderAnimator = animator;
        }

        public Builder with(Animator animator) {
            mTogether = true;
            mChildren.add(animator);
            return this;
        }

        public Builder before(Animator animator) {
            mTogether = false;
            int index = mChildren.indexOf(mBuilderAnimator);
            if (index >= 0) mChildren.add(index, animator);
            else mChildren.add(animator);
            return this;
        }

        public Builder after(Animator animator) {
            mTogether = false;
            mChildren.add(animator);
            return this;
        }
    }
}
