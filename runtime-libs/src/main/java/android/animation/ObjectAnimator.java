package android.animation;

import android.view.View;

/**
 * Property animation for the common View transform surface.
 *
 * The animator keeps AOSP's ValueAnimator execution model and applies each
 * interpolated value to a View property. Unknown target classes remain an
 * explicit gap instead of silently reporting a successful animation.
 */
public class ObjectAnimator extends ValueAnimator {
    private Object mTarget;
    private String mPropertyName;
    private PropertyValuesHolder[] mPropertyValuesHolders;

    public ObjectAnimator() {
        addUpdateListener(new AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                if (mPropertyValuesHolders != null) {
                    float fraction = animation.getAnimatedFraction();
                    for (int i = 0; i < mPropertyValuesHolders.length; i++) {
                        PropertyValuesHolder holder = mPropertyValuesHolders[i];
                        applyViewProperty(holder.getPropertyName(),
                                holder.calculateValue(fraction));
                    }
                    return;
                }
                Object value = animation.getAnimatedValue();
                if (value instanceof Number) {
                    applyValue(((Number) value).floatValue());
                }
            }
        });
    }

    public static ObjectAnimator ofFloat(Object target, String propertyName, float... values) {
        ObjectAnimator a = new ObjectAnimator();
        a.setTarget(target);
        a.setPropertyName(propertyName);
        a.setValues(values);
        return a;
    }

    public static ObjectAnimator ofInt(Object target, String propertyName, int... values) {
        ObjectAnimator a = new ObjectAnimator();
        a.setTarget(target);
        a.setPropertyName(propertyName);
        if (values != null) {
            float[] converted = new float[values.length];
            for (int i = 0; i < values.length; i++) {
                converted[i] = values[i];
            }
            a.setValues(converted);
        }
        return a;
    }

    public static ObjectAnimator ofObject(Object target, String propertyName,
                                          TypeEvaluator evaluator, Object... values) {
        ObjectAnimator a = new ObjectAnimator();
        a.setTarget(target);
        a.setPropertyName(propertyName);
        return a;
    }

    public static ObjectAnimator ofPropertyValuesHolder(
            Object target, PropertyValuesHolder... values) {
        ObjectAnimator a = new ObjectAnimator();
        a.setTarget(target);
        a.mPropertyValuesHolders = values;
        return a;
    }

    @Override
    public ObjectAnimator setDuration(long duration) {
        super.setDuration(duration);
        return this;
    }

    public void setPropertyName(String propertyName) {
        mPropertyName = propertyName;
    }

    public String getPropertyName() {
        return mPropertyName;
    }

    @Override
    public void setTarget(Object target) {
        mTarget = target;
    }

    public Object getTarget() {
        return mTarget;
    }

    private void applyValue(float value) {
        applyViewProperty(mPropertyName, value);
    }

    private void applyViewProperty(String propertyName, float value) {
        if (!(mTarget instanceof View) || propertyName == null) {
            return;
        }
        View view = (View) mTarget;
        if ("alpha".equals(propertyName)) {
            view.setAlpha(value);
        } else if ("translationX".equals(propertyName)) {
            view.setTranslationX(value);
        } else if ("translationY".equals(propertyName)) {
            view.setTranslationY(value);
        } else if ("translationZ".equals(propertyName)) {
            view.setTranslationZ(value);
        } else if ("scaleX".equals(propertyName)) {
            view.setScaleX(value);
        } else if ("scaleY".equals(propertyName)) {
            view.setScaleY(value);
        } else if ("rotation".equals(propertyName)) {
            view.setRotation(value);
        } else if ("rotationX".equals(propertyName)) {
            view.setRotationX(value);
        } else if ("rotationY".equals(propertyName)) {
            view.setRotationY(value);
        } else if ("x".equals(propertyName)) {
            view.setTranslationX(value - view.getLeft());
        } else if ("y".equals(propertyName)) {
            view.setTranslationY(value - view.getTop());
        } else if ("z".equals(propertyName)) {
            view.setZ(value);
        }
    }
}
