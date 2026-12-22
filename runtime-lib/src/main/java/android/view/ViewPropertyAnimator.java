package android.view;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.TimeInterpolator;
import android.animation.ValueAnimator;

/**
 * View property animator backed by the guest ValueAnimator frame pump.
 */
public class ViewPropertyAnimator {
    private final View mView;

    private long mDuration = -1L;
    private long mStartDelay = -1L;
    private TimeInterpolator mInterpolator;
    private Animator.AnimatorListener mListener;
    private ValueAnimator.AnimatorUpdateListener mUpdateListener;
    private Runnable mStartAction;
    private Runnable mEndAction;
    private ValueAnimator mAnimator;
    private boolean mAutoStartScheduled;
    private int mStartToken;

    private boolean mHasAlpha;
    private boolean mHasTranslationX;
    private boolean mHasTranslationY;
    private boolean mHasTranslationZ;
    private boolean mHasScaleX;
    private boolean mHasScaleY;
    private boolean mHasRotation;
    private boolean mHasRotationX;
    private boolean mHasRotationY;
    private boolean mHasZ;

    private float mAlpha;
    private float mTranslationX;
    private float mTranslationY;
    private float mTranslationZ;
    private float mScaleX;
    private float mScaleY;
    private float mRotation;
    private float mRotationX;
    private float mRotationY;
    private float mZ;

    private float mStartAlpha;
    private float mStartTranslationX;
    private float mStartTranslationY;
    private float mStartTranslationZ;
    private float mStartScaleX;
    private float mStartScaleY;
    private float mStartRotation;
    private float mStartRotationX;
    private float mStartRotationY;
    private float mStartZ;

    public ViewPropertyAnimator() {
        this(null);
    }

    public ViewPropertyAnimator(View view) {
        this.mView = view;
    }

    public ViewPropertyAnimator setDuration(long duration) {
        this.mDuration = duration;
        return this;
    }

    public long getDuration() {
        return this.mDuration;
    }

    public ViewPropertyAnimator setStartDelay(long startDelay) {
        this.mStartDelay = startDelay;
        return this;
    }

    public long getStartDelay() {
        return this.mStartDelay;
    }

    public ViewPropertyAnimator setInterpolator(TimeInterpolator value) {
        this.mInterpolator = value;
        return this;
    }

    public TimeInterpolator getInterpolator() {
        return this.mInterpolator;
    }

    public ViewPropertyAnimator setListener(Animator.AnimatorListener listener) {
        this.mListener = listener;
        return this;
    }

    public ViewPropertyAnimator withEndAction(Runnable runnable) {
        this.mEndAction = runnable;
        return this;
    }

    public ViewPropertyAnimator withStartAction(Runnable runnable) {
        this.mStartAction = runnable;
        return this;
    }

    public ViewPropertyAnimator withLayer() {
        return this;
    }

    public ViewPropertyAnimator setUpdateListener(
            ValueAnimator.AnimatorUpdateListener listener) {
        this.mUpdateListener = listener;
        return this;
    }

    // AOSP semantics: property setters schedule the animation to start on the
    // next animation frame; callers are not required to call start(). RecyclerView's
    // DefaultItemAnimator relies on this (view.animate().alpha(1).setDuration(...)).
    private void scheduleAutoStart() {
        if (mView == null || mAutoStartScheduled) return;
        mAutoStartScheduled = true;
        final int token = ++mStartToken;
        mView.postOnAnimation(new Runnable() {
            @Override
            public void run() {
                if (token != mStartToken || !mAutoStartScheduled) return;
                mAutoStartScheduled = false;
                start();
            }
        });
    }

    public ViewPropertyAnimator alpha(float value) {
        mHasAlpha = true;
        mAlpha = value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator translationX(float value) {
        mHasTranslationX = true;
        mTranslationX = value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator translationY(float value) {
        mHasTranslationY = true;
        mTranslationY = value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator translationZ(float value) {
        mHasTranslationZ = true;
        mTranslationZ = value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator scaleX(float value) {
        mHasScaleX = true;
        mScaleX = value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator scaleY(float value) {
        mHasScaleY = true;
        mScaleY = value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator alphaBy(float value) {
        float current = mHasAlpha ? mAlpha : (mView != null ? mView.getAlpha() : 1f);
        mHasAlpha = true;
        mAlpha = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator translationXBy(float value) {
        float current = mHasTranslationX ? mTranslationX : (mView != null ? mView.getTranslationX() : 0f);
        mHasTranslationX = true;
        mTranslationX = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator translationYBy(float value) {
        float current = mHasTranslationY ? mTranslationY : (mView != null ? mView.getTranslationY() : 0f);
        mHasTranslationY = true;
        mTranslationY = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator translationZBy(float value) {
        float current = mHasTranslationZ ? mTranslationZ : (mView != null ? mView.getTranslationZ() : 0f);
        mHasTranslationZ = true;
        mTranslationZ = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator scaleXBy(float value) {
        float current = mHasScaleX ? mScaleX : (mView != null ? mView.getScaleX() : 1f);
        mHasScaleX = true;
        mScaleX = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator scaleYBy(float value) {
        float current = mHasScaleY ? mScaleY : (mView != null ? mView.getScaleY() : 1f);
        mHasScaleY = true;
        mScaleY = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator rotationBy(float value) {
        float current = mHasRotation ? mRotation : (mView != null ? mView.getRotation() : 0f);
        mHasRotation = true;
        mRotation = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator rotationXBy(float value) {
        float current = mHasRotationX ? mRotationX : (mView != null ? mView.getRotationX() : 0f);
        mHasRotationX = true;
        mRotationX = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator rotationYBy(float value) {
        float current = mHasRotationY ? mRotationY : (mView != null ? mView.getRotationY() : 0f);
        mHasRotationY = true;
        mRotationY = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator xBy(float value) {
        float current = mHasTranslationX ? mTranslationX : (mView != null ? mView.getTranslationX() : 0f);
        mHasTranslationX = true;
        mTranslationX = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator yBy(float value) {
        float current = mHasTranslationY ? mTranslationY : (mView != null ? mView.getTranslationY() : 0f);
        mHasTranslationY = true;
        mTranslationY = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator zBy(float value) {
        float current = mHasZ ? mZ : (mView != null ? mView.getZ() : 0f);
        mHasZ = true;
        mZ = current + value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator rotation(float value) {
        mHasRotation = true;
        mRotation = value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator rotationX(float value) {
        mHasRotationX = true;
        mRotationX = value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator rotationY(float value) {
        mHasRotationY = true;
        mRotationY = value;
        scheduleAutoStart();
        return this;
    }

    public ViewPropertyAnimator x(float value) {
        return translationX(mView != null ? value - mView.getLeft() : value);
    }

    public ViewPropertyAnimator y(float value) {
        return translationY(mView != null ? value - mView.getTop() : value);
    }

    public ViewPropertyAnimator z(float value) {
        mHasZ = true;
        mZ = value;
        scheduleAutoStart();
        return this;
    }

    public void start() {
        mAutoStartScheduled = false;
        ++mStartToken;
        if (mView == null) {
            return;
        }
        cancel();
        captureStartValues();
        mAnimator = ValueAnimator.ofFloat(0f, 1f);
        mAnimator.setDuration(mDuration >= 0L ? mDuration : 300L);
        mAnimator.setStartDelay(mStartDelay > 0L ? mStartDelay : 0L);
        mAnimator.setInterpolator(mInterpolator);
        if (mListener != null) {
            mAnimator.addListener(mListener);
        }
        mAnimator.addListener(new AnimatorListenerAdapter() {
            @Override
            public void onAnimationStart(Animator animation) {
                if (mStartAction != null) {
                    mStartAction.run();
                }
            }

            @Override
            public void onAnimationEnd(Animator animation) {
                if (mEndAction != null) {
                    mEndAction.run();
                }
            }
        });
        mAnimator.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                applyFraction(animation.getAnimatedFraction());
                if (mUpdateListener != null) {
                    mUpdateListener.onAnimationUpdate(animation);
                }
            }
        });
        mAnimator.start();
    }

    public void cancel() {
        mAutoStartScheduled = false;
        ++mStartToken;
        if (mAnimator != null) {
            mAnimator.cancel();
            mAnimator = null;
        }
    }

    private void captureStartValues() {
        mStartAlpha = mView.getAlpha();
        mStartTranslationX = mView.getTranslationX();
        mStartTranslationY = mView.getTranslationY();
        mStartTranslationZ = mView.getTranslationZ();
        mStartScaleX = mView.getScaleX();
        mStartScaleY = mView.getScaleY();
        mStartRotation = mView.getRotation();
        mStartRotationX = mView.getRotationX();
        mStartRotationY = mView.getRotationY();
        mStartZ = mView.getZ();
    }

    private void applyFraction(float fraction) {
        if (mHasAlpha) mView.setAlpha(lerp(mStartAlpha, mAlpha, fraction));
        if (mHasTranslationX) {
            mView.setTranslationX(lerp(mStartTranslationX, mTranslationX, fraction));
        }
        if (mHasTranslationY) {
            mView.setTranslationY(lerp(mStartTranslationY, mTranslationY, fraction));
        }
        if (mHasTranslationZ) {
            mView.setTranslationZ(lerp(mStartTranslationZ, mTranslationZ, fraction));
        }
        if (mHasScaleX) mView.setScaleX(lerp(mStartScaleX, mScaleX, fraction));
        if (mHasScaleY) mView.setScaleY(lerp(mStartScaleY, mScaleY, fraction));
        if (mHasRotation) mView.setRotation(lerp(mStartRotation, mRotation, fraction));
        if (mHasRotationX) mView.setRotationX(lerp(mStartRotationX, mRotationX, fraction));
        if (mHasRotationY) mView.setRotationY(lerp(mStartRotationY, mRotationY, fraction));
        if (mHasZ) mView.setZ(lerp(mStartZ, mZ, fraction));
    }

    private static float lerp(float start, float end, float fraction) {
        return start + (end - start) * fraction;
    }
}
