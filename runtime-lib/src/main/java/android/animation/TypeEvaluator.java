package android.animation;

/** Guest type evaluator used by ValueAnimator and ObjectAnimator. */
public interface TypeEvaluator<T> {
    T evaluate(float fraction, T startValue, T endValue);
}
