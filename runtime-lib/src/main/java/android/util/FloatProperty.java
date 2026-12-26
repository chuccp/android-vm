package android.util;

/**
 * Guest 侧 android.util.FloatProperty（AOSP 公开面语义）。
 *
 * <p>子类只需实现 {@link #setValue(Object, float)} 与继承的
 * {@link #get(Object)}；值对象 set 直接拆箱委托到 float 写法，避免反射。
 */
public abstract class FloatProperty<T> extends Property<T, Float> {

    public FloatProperty(String name) {
        super(null, name);
    }

    public abstract void setValue(T object, float value);

    @Override
    public final void set(T object, Float value) {
        setValue(object, value == null ? 0f : value.floatValue());
    }
}
