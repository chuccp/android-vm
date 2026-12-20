package android.util;

/**
 * VM 内部 AttributeSet 载体：把 XML 元素的属性按资源 id（而非名称）保存，
 * 供 Context.obtainStyledAttributes(AttributeSet, int[]) 按 AOSP 风格
 * 「styleable 属性 id 匹配」装配 TypedArray。资源名被混淆（名为空）的
 * app 属性也能被 ConstraintLayout 等库构建器正确读取。
 */
public class VmAttributeSet implements AttributeSet {
    public int[] resIds;
    public int[] types;
    public int[] datas;
    public String[] values;

    public VmAttributeSet(int[] resIds, int[] types, int[] datas, String[] values) {
        this.resIds = resIds != null ? resIds : new int[0];
        this.types = types != null ? types : new int[0];
        this.datas = datas != null ? datas : new int[0];
        this.values = values != null ? values : new String[0];
    }

    public int getAttributeCount() {
        return resIds.length;
    }

    public String getAttributeName(int index) {
        return index >= 0 && index < resIds.length ? "" : null;
    }

    public String getAttributeValue(int index) {
        return index >= 0 && index < values.length ? values[index] : null;
    }

    public String getAttributeValue(String namespace, String name) {
        return null;
    }

    public String getPositionDescription() {
        return "";
    }

    public int getAttributeNameResource(int index) {
        return index >= 0 && index < resIds.length ? resIds[index] : 0;
    }

    public int getAttributeListValue(String namespace, String attribute, String[] options,
                                     int defaultValue) {
        return defaultValue;
    }

    public boolean getAttributeBooleanValue(String namespace, String attribute,
                                            boolean defaultValue) {
        return defaultValue;
    }

    public int getAttributeResourceValue(String namespace, String attribute,
                                         int defaultValue) {
        return defaultValue;
    }

    public int getAttributeIntValue(String namespace, String attribute, int defaultValue) {
        return defaultValue;
    }

    public int getAttributeUnsignedIntValue(String namespace, String attribute,
                                            int defaultValue) {
        return defaultValue;
    }

    public float getAttributeFloatValue(String namespace, String attribute,
                                        float defaultValue) {
        return defaultValue;
    }

    public int getAttributeListValue(int index, String[] options, int defaultValue) {
        return defaultValue;
    }

    public boolean getAttributeBooleanValue(int index, boolean defaultValue) {
        return defaultValue;
    }

    public int getAttributeResourceValue(int index, int defaultValue) {
        return getAttributeIntValue(index, defaultValue);
    }

    public int getAttributeIntValue(int index, int defaultValue) {
        return index >= 0 && index < datas.length ? datas[index] : defaultValue;
    }

    public int getAttributeUnsignedIntValue(int index, int defaultValue) {
        return getAttributeIntValue(index, defaultValue);
    }

    public float getAttributeFloatValue(int index, float defaultValue) {
        return index >= 0 && index < datas.length
                ? Float.intBitsToFloat(datas[index]) : defaultValue;
    }

    public String getClassAttribute() {
        return null;
    }

    public int getStyleAttribute() {
        return 0;
    }
}
