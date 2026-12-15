package android.util;

import java.lang.reflect.Method;

/** Guest implementation of android.util.Property backed by guest reflection. */
public abstract class Property<T, V> {
    private final Class<T> mType;
    private final String mName;

    public Property(Class<T> type, String name) {
        mType = type;
        mName = name;
    }

    public abstract V get(T object);

    public abstract void set(T object, V value);

    public String getName() {
        return mName;
    }

    public Class<T> getType() {
        return mType;
    }

    public static <T, V> Property<T, V> of(Class<T> type, Class<V> valueType,
                                           String name) {
        return new ReflectiveProperty<T, V>(type, name);
    }

    private static String capitalize(String name) {
        if (name == null || name.length() == 0) return name == null ? "" : name;
        char first = name.charAt(0);
        if (first >= 'a' && first <= 'z') first = (char) (first - 32);
        return first + name.substring(1);
    }

    private static final class ReflectiveProperty<T, V> extends Property<T, V> {
        private final Method mGetter;
        private final Method mSetter;

        ReflectiveProperty(Class<T> type, String name) {
            super(type, name);
            String suffix = capitalize(name);
            Method getter = null;
            Method setter = null;
            if (type != null) {
                try {
                    Method[] methods = type.getMethods();
                    if (methods != null) {
                        for (int i = 0; i < methods.length; i++) {
                            Method method = methods[i];
                            if (method == null) continue;
                            String methodName = method.getName();
                            Class<?>[] params = method.getParameterTypes();
                            int count = params == null ? 0 : params.length;
                            if (getter == null && count == 0
                                    && (("get" + suffix).equals(methodName)
                                        || ("is" + suffix).equals(methodName))) {
                                getter = method;
                            } else if (setter == null && count == 1
                                    && ("set" + suffix).equals(methodName)) {
                                setter = method;
                            }
                        }
                    }
                } catch (Throwable ignored) {
                }
            }
            mGetter = getter;
            mSetter = setter;
        }

        @Override
        @SuppressWarnings("unchecked")
        public V get(T object) {
            if (mGetter == null) return null;
            try {
                return (V) mGetter.invoke(object);
            } catch (Throwable error) {
                throw new RuntimeException(error);
            }
        }

        @Override
        public void set(T object, V value) {
            if (mSetter == null) {
                throw new RuntimeException("No setter for property " + getName());
            }
            try {
                mSetter.invoke(object, new Object[] { value });
            } catch (Throwable error) {
                throw new RuntimeException(error);
            }
        }
    }
}
