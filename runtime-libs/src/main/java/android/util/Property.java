package android.util;

import java.lang.reflect.Field;
import java.lang.reflect.Method;

/** Typed accessor used by ObjectAnimator/PropertyValuesHolder. */
public abstract class Property<T, V> {
    private final String mName;
    private final Class<V> mType;

    public Property(Class<V> type, String name) {
        mName = name;
        mType = type;
    }

    public abstract V get(T object);

    public abstract void set(T object, V value);

    public String getName() {
        return mName;
    }

    public Class<V> getType() {
        return mType;
    }

    public static <T, V> Property<T, V> of(Class<T> hostType, Class<V> valueType,
                                           String name) {
        return new ReflectiveProperty<T, V>(hostType, valueType, name);
    }

    public static <T> Property<T, Integer> ofInt(Class<T> hostType, String name) {
        return new ReflectiveProperty<T, Integer>(hostType, Integer.class, name);
    }

    public static <T> Property<T, Float> ofFloat(Class<T> hostType, String name) {
        return new ReflectiveProperty<T, Float>(hostType, Float.class, name);
    }

    public static <T, V> Property<T, V> ofObject(Class<T> hostType, Class<V> valueType,
                                                 String name) {
        return of(hostType, valueType, name);
    }

    private static final class ReflectiveProperty<T, V> extends Property<T, V> {
        private final Class<T> mHostType;

        ReflectiveProperty(Class<T> hostType, Class<V> valueType, String name) {
            super(valueType, name);
            mHostType = hostType;
        }

        @Override
        @SuppressWarnings("unchecked")
        public V get(T object) {
            String suffix = Character.toUpperCase(getName().charAt(0)) + getName().substring(1);
            try {
                Method method = mHostType.getMethod("get" + suffix);
                return (V) method.invoke(object);
            } catch (Throwable ignored) {
            }
            try {
                Method method = mHostType.getMethod("is" + suffix);
                return (V) method.invoke(object);
            } catch (Throwable ignored) {
            }
            try {
                Field field = mHostType.getField(getName());
                return (V) field.get(object);
            } catch (Throwable ignored) {
                throw new IllegalArgumentException("No getter/field for " + getName());
            }
        }

        @Override
        public void set(T object, V value) {
            String suffix = Character.toUpperCase(getName().charAt(0)) + getName().substring(1);
            String setterName = "set" + suffix;
            Method[] methods = mHostType.getMethods();
            for (int i = 0; i < methods.length; i++) {
                Method method = methods[i];
                if (!setterName.equals(method.getName())
                        || method.getParameterTypes().length != 1) continue;
                try {
                    method.invoke(object, coerce(value, method.getParameterTypes()[0]));
                    return;
                } catch (Throwable ignored) {
                }
            }
            try {
                Field field = mHostType.getField(getName());
                field.set(object, coerce(value, field.getType()));
                return;
            } catch (Throwable ignored) {
            }
            throw new IllegalArgumentException("No setter/field for " + getName());
        }

        private static Object coerce(Object value, Class type) {
            if (!(value instanceof Number)) return value;
            Number number = (Number) value;
            if (type == float.class || type == Float.class) return number.floatValue();
            if (type == int.class || type == Integer.class) return number.intValue();
            if (type == double.class || type == Double.class) return number.doubleValue();
            if (type == long.class || type == Long.class) return number.longValue();
            return value;
        }
    }
}
