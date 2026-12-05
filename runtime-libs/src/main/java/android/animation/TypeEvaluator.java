package android.animation;

/** Computes an intermediate animated object value. */
public interface TypeEvaluator<T> {
    T evaluate(float fraction, T startValue, T endValue);
}
