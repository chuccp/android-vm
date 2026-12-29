package android.animation;

import android.util.Property;

/**
 * Guest ObjectAnimator: a fraction ValueAnimator that applies one or more
 * PropertyValuesHolder values to its target on every animation frame.
 */
public class ObjectAnimator extends ValueAnimator {
    private Object mTarget;
    private PropertyValuesHolder[] mValues;

    public ObjectAnimator() {
        super();
        setValues(0f, 1f);
        addUpdateListener(new AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                applyValues(animation.getAnimatedFraction());
            }
        });
    }

    private void syncHolderValues() {
        if (mValues != null) setValues(mValues);
    }

    public static ObjectAnimator ofFloat(Object target, String propertyName,
                                         float... values) {
        ObjectAnimator animator = new ObjectAnimator();
        animator.mTarget = target;
        animator.mValues = new PropertyValuesHolder[] {
                PropertyValuesHolder.ofFloat(propertyName, values)
        };
        animator.syncHolderValues();
        return animator;
    }

    public static ObjectAnimator ofFloat(Object target, Property property,
                                         float... values) {
        ObjectAnimator animator = new ObjectAnimator();
        animator.mTarget = target;
        animator.mValues = new PropertyValuesHolder[] {
                PropertyValuesHolder.ofProperty(property, values)
        };
        animator.syncHolderValues();
        return animator;
    }

    public static ObjectAnimator ofInt(Object target, String propertyName,
                                       int... values) {
        ObjectAnimator animator = new ObjectAnimator();
        animator.mTarget = target;
        animator.mValues = new PropertyValuesHolder[] {
                PropertyValuesHolder.ofInt(propertyName, values)
        };
        animator.syncHolderValues();
        return animator;
    }

    public static ObjectAnimator ofInt(Object target, Property property,
                                       int... values) {
        ObjectAnimator animator = new ObjectAnimator();
        animator.mTarget = target;
        animator.mValues = new PropertyValuesHolder[] {
                PropertyValuesHolder.ofPropertyInt(property, values)
        };
        animator.syncHolderValues();
        return animator;
    }

    public static ObjectAnimator ofObject(Object target, String propertyName,
                                          TypeEvaluator evaluator,
                                          Object... values) {
        ObjectAnimator animator = new ObjectAnimator();
        animator.mTarget = target;
        animator.mValues = new PropertyValuesHolder[] {
                PropertyValuesHolder.ofObject(propertyName, evaluator, values)
        };
        animator.syncHolderValues();
        return animator;
    }

    public static ObjectAnimator ofObject(Object target, Property property,
                                          TypeEvaluator evaluator,
                                          Object... values) {
        ObjectAnimator animator = new ObjectAnimator();
        animator.mTarget = target;
        animator.mValues = new PropertyValuesHolder[] {
                PropertyValuesHolder.ofPropertyObject(property, evaluator, values)
        };
        animator.syncHolderValues();
        return animator;
    }

    public static ObjectAnimator ofPropertyValuesHolder(
            Object target, PropertyValuesHolder... values) {
        ObjectAnimator animator = new ObjectAnimator();
        animator.mTarget = target;
        animator.mValues = values;
        animator.syncHolderValues();
        return animator;
    }

    @Override
    public void setTarget(Object target) {
        mTarget = target;
    }

    @Override
    public ObjectAnimator setDuration(long duration) {
        super.setDuration(duration);
        return this;
    }

    public Object getTarget() {
        return mTarget;
    }

    private void applyValues(float fraction) {
        if (mValues == null) return;
        for (int i = 0; i < mValues.length; i++) {
            if (mValues[i] != null) mValues[i].apply(mTarget, fraction);
        }
    }

    @Override
    public void start() {
        if (mTarget != null && mValues != null) {
            for (int i = 0; i < mValues.length; i++) {
                if (mValues[i] != null) mValues[i].setup(mTarget);
            }
        }
        super.start();
    }
}
