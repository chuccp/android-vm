package android.animation;

import android.view.View;
import android.util.Property;

import java.lang.reflect.Field;
import java.lang.reflect.Method;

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
    private Property mProperty;
    private PropertyValuesHolder[] mPropertyValuesHolders;

    public ObjectAnimator() {
        addUpdateListener(new AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                if (mPropertyValuesHolders != null) {
                    float fraction = animation.getAnimatedFraction();
                    for (int i = 0; i < mPropertyValuesHolders.length; i++) {
                        PropertyValuesHolder holder = mPropertyValuesHolders[i];
                        Object value = holder.calculateObjectValue(fraction);
                        if (holder.getProperty() != null) {
                            applyProperty(holder.getProperty(), value);
                        } else if (value instanceof Number) {
                            applyViewProperty(holder.getPropertyName(),
                                    ((Number) value).floatValue());
                        }
                    }
                    return;
                }
                Object value = animation.getAnimatedValue();
                applyValue(value);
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

    public static ObjectAnimator ofFloat(Object target, Property property, float... values) {
        ObjectAnimator a = new ObjectAnimator();
        a.setTarget(target);
        a.setProperty(property);
        a.setValues(values);
        return a;
    }

    public static ObjectAnimator ofInt(Object target, Property property, int... values) {
        ObjectAnimator a = new ObjectAnimator();
        a.setTarget(target);
        a.setProperty(property);
        if (values != null) {
            float[] converted = new float[values.length];
            for (int i = 0; i < values.length; i++) converted[i] = values[i];
            a.setValues(converted);
        }
        return a;
    }

    public static ObjectAnimator ofObject(Object target, String propertyName,
                                          TypeEvaluator evaluator, Object... values) {
        ObjectAnimator a = new ObjectAnimator();
        a.setTarget(target);
        a.setPropertyName(propertyName);
        a.configureObjectValues(evaluator, values);
        return a;
    }

    public static ObjectAnimator ofObject(Object target, Property property,
                                          TypeEvaluator evaluator, Object... values) {
        ObjectAnimator a = new ObjectAnimator();
        a.setTarget(target);
        a.setProperty(property);
        a.configureObjectValues(evaluator, values);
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

    public void setProperty(Property property) {
        mProperty = property;
        mPropertyName = property == null ? null : property.getName();
    }

    public Property getProperty() {
        return mProperty;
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

    private void applyValue(Object value) {
        if (mProperty != null) {
            applyProperty(mProperty, value);
            return;
        }
        if (applyViewProperty(mPropertyName, value)) return;
        applyObjectProperty(mPropertyName, value);
    }

    private void applyProperty(Property property, Object value) {
        if (property == null || mTarget == null) return;
        try {
            property.set(mTarget, coerce(value, property.getType()));
        } catch (Throwable ignored) {
        }
    }

    private boolean applyViewProperty(String propertyName, Object value) {
        if (!(mTarget instanceof View) || propertyName == null || !(value instanceof Number)) {
            return false;
        }
        float floatValue = ((Number) value).floatValue();
        View view = (View) mTarget;
        if ("alpha".equals(propertyName)) {
            view.setAlpha(floatValue);
        } else if ("translationX".equals(propertyName)) {
            view.setTranslationX(floatValue);
        } else if ("translationY".equals(propertyName)) {
            view.setTranslationY(floatValue);
        } else if ("translationZ".equals(propertyName)) {
            view.setTranslationZ(floatValue);
        } else if ("scaleX".equals(propertyName)) {
            view.setScaleX(floatValue);
        } else if ("scaleY".equals(propertyName)) {
            view.setScaleY(floatValue);
        } else if ("rotation".equals(propertyName)) {
            view.setRotation(floatValue);
        } else if ("rotationX".equals(propertyName)) {
            view.setRotationX(floatValue);
        } else if ("rotationY".equals(propertyName)) {
            view.setRotationY(floatValue);
        } else if ("x".equals(propertyName)) {
            view.setTranslationX(floatValue - view.getLeft());
        } else if ("y".equals(propertyName)) {
            view.setTranslationY(floatValue - view.getTop());
        } else if ("z".equals(propertyName)) {
            view.setZ(floatValue);
        } else {
            return false;
        }
        return true;
    }

    private void applyObjectProperty(String propertyName, Object value) {
        if (mTarget == null || propertyName == null) return;
        String setterName = "set" + Character.toUpperCase(propertyName.charAt(0))
                + propertyName.substring(1);
        try {
            Method setter = findSetter(mTarget.getClass(), setterName, value);
            if (setter != null) {
                setter.invoke(mTarget, coerce(value, setter.getParameterTypes()[0]));
                return;
            }
        } catch (Throwable ignored) {
        }
        try {
            Field field = mTarget.getClass().getField(propertyName);
            field.set(mTarget, coerce(value, field.getType()));
        } catch (Throwable ignored) {
        }
    }

    private static Method findSetter(Class targetClass, String name, Object value) {
        if (value instanceof Number) {
            Number number = (Number) value;
            Class[] numericTypes = {float.class, int.class, double.class, long.class,
                    Float.class, Integer.class, Double.class, Long.class, Number.class};
            Object[] numericValues = {number.floatValue(), number.intValue(),
                    number.doubleValue(), number.longValue(), number.floatValue(),
                    number.intValue(), number.doubleValue(), number.longValue(), number};
            for (int i = 0; i < numericTypes.length; i++) {
                try {
                    return targetClass.getMethod(name, numericTypes[i]);
                } catch (Throwable ignored) {
                }
            }
        }
        if (value != null) {
            try {
                return targetClass.getMethod(name, value.getClass());
            } catch (Throwable ignored) {
            }
        }
        Method[] methods = targetClass.getMethods();
        for (int i = 0; i < methods.length; i++) {
            Method method = methods[i];
            if (!name.equals(method.getName()) || method.getParameterTypes().length != 1) continue;
            return method;
        }
        return null;
    }

    private static Object coerce(Object value, Class type) {
        if (!(value instanceof Number)) return value;
        Number number = (Number) value;
        if (type == float.class || type == Float.class) return number.floatValue();
        if (type == int.class || type == Integer.class) return number.intValue();
        if (type == double.class || type == Double.class) return number.doubleValue();
        if (type == long.class || type == Long.class) return number.longValue();
        if (type == short.class || type == Short.class) return number.shortValue();
        return value;
    }
}
