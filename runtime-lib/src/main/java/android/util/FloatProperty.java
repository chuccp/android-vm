package android.util;

/**
 * Guest 侧 android.util.FloatProperty（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class FloatProperty<T> extends android.util.Property<T, java.lang.Float> {

    public FloatProperty(java.lang.String a0) {
        super((Class<T>) null, a0);
    }

    public void setValue(T a0, float a1) {
    }

    public void set(T a0, java.lang.Float a1) {
    }

    public java.lang.Float get(T a0) {
        return null;
    }
}
