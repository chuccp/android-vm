package android.content.res;

import android.graphics.drawable.Drawable;
import android.util.DisplayMetrics;
import android.util.TypedValue;

/**
 * 类型化属性表（AOSP android.content.res.TypedArray 公开面；§31.7 C 档 lib——
 * 复杂类禁 native：值表数据载体 + 类型化取值；由 Resources.obtainStyledAttributes
 * 资源缝装配）。
 */
public class TypedArray {

    Resources mResources;
    int[] mRsrcs;
    int[] mData;
    int mLength;
    boolean mRecycled;

    public TypedArray(Resources resources, int[] rsrcs, int[] data, int length) {
        this.mResources = resources;
        this.mRsrcs = rsrcs;
        this.mData = data;
        this.mLength = length;
    }

    /** 资源属性集面：TYPE_STRING 槽的数据是 mStrings 下标。 */
    public TypedArray(Resources resources, int[] rsrcs, int[] data, int length,
                      String[] strings) {
        this(resources, rsrcs, data, length);
        this.mStrings = strings;
    }

    private int[] mIndexMap;

    private int[] indexMap() {
        int[] map = this.mIndexMap;
        if (map != null) return map;
        int count = 0;
        for (int i = 0; i < this.mLength; i++) {
            if (this.mRsrcs[i] != 0) count++;
        }
        map = new int[count];
        int at = 0;
        for (int i = 0; i < this.mLength; i++) {
            if (this.mRsrcs[i] != 0) map[at++] = i;
        }
        this.mIndexMap = map;
        return map;
    }

    public int getIndexCount() {
        return indexMap().length;
    }

    public int getIndex(int at) {
        int[] map = indexMap();
        return at < 0 || at >= map.length ? -1 : map[at];
    }

    public Resources getResources() {
        return this.mResources;
    }

    public CharSequence getText(int index) {
        return getString(index);
    }

    public String getString(int index) {
        Object v = getValueOrNull(index);
        return v instanceof String ? (String) v : (v != null ? String.valueOf(v) : null);
    }

    public int getLength(int index) {
        String s = getString(index);
        return s != null ? s.length() : -1;
    }

    public String getNonResourceString(int index) {
        return getString(index);
    }

    public int getResourceId(int index, int defValue) {
        if (index < 0 || index >= this.mLength || this.mData == null) return defValue;
        int base = index * 6;
        if (base + 1 >= this.mData.length) return defValue;
        int type = this.mData[base];
        if (type == TypedValue.TYPE_NULL) return defValue;
        // AOSP：STYLE_RESOURCE_ID 槽保存属性值引用的资源 id；已被解析成终值
        // （如 @color/xxx -> ARGB）时也要能取回引用 id，供主题替换/再解析使用。
        if (base + 3 < this.mData.length && this.mData[base + 3] != 0) {
            return this.mData[base + 3];
        }
        if (type == TypedValue.TYPE_REFERENCE) return this.mData[base + 1];
        return defValue;
    }

    public int getColor(int index, int defValue) {
        if (index < 0 || index >= this.mLength || this.mData == null) return defValue;
        int base = index * 6;
        if (base + 1 >= this.mData.length) return defValue;
        int type = this.mData[base];
        int data = this.mData[base + 1];
        if (type == TypedValue.TYPE_INT_COLOR_ARGB8
                || type == TypedValue.TYPE_INT_COLOR_RGB8
                || type == TypedValue.TYPE_INT_COLOR_ARGB4
                || type == TypedValue.TYPE_INT_COLOR_RGB4) {
            return data;
        }
        if (type == TypedValue.TYPE_REFERENCE && this.mResources != null) {
            try {
                return this.mResources.getColor(data);
            } catch (RuntimeException e) {
                return defValue;
            }
        }
        if (type == TypedValue.TYPE_NULL) return defValue;
        return data;
    }

    public ColorStateList getColorStateList(int index) {
        return ColorStateList.valueOf(getColor(index, 0));
    }

    public boolean getBoolean(int index, boolean defValue) {
        return getInt(index, defValue ? 1 : 0) != 0;
    }

    public int getInt(int index, int defValue) {
        if (!hasValue(index)) return defValue;
        int type = getType(index);
        int data = rawData(index);
        switch (type) {
            case TypedValue.TYPE_INT_DEC:
            case TypedValue.TYPE_INT_HEX:
            case TypedValue.TYPE_INT_BOOLEAN:
                return data;
            case TypedValue.TYPE_INT_COLOR_ARGB8:
            case TypedValue.TYPE_INT_COLOR_RGB8:
            case TypedValue.TYPE_INT_COLOR_ARGB4:
            case TypedValue.TYPE_INT_COLOR_RGB4:
                return data;
            default:
                return defValue;
        }
    }

    public int getInteger(int index, int defValue) {
        return getInt(index, defValue);
    }

    public float getFloat(int index, float defValue) {
        if (!hasValue(index)) return defValue;
        int type = getType(index);
        int data = rawData(index);
        switch (type) {
            case TypedValue.TYPE_FLOAT:
                return Float.intBitsToFloat(data);
            case TypedValue.TYPE_DIMENSION:
                // AOSP getFloat：维度返回其“基础单位值”（如 16dp -> 16.0），
                // 像素换算由 getDimension/getDimensionPixelSize 负责。
                return TypedValue.complexToFloat(data);
            case TypedValue.TYPE_INT_DEC:
            case TypedValue.TYPE_INT_HEX:
            case TypedValue.TYPE_INT_BOOLEAN:
                return (float) data;
            default:
                return defValue;
        }
    }

    public float getDimension(int index, float defValue) {
        if (!hasValue(index) || getType(index) != TypedValue.TYPE_DIMENSION) return defValue;
        return TypedValue.complexToDimension(rawData(index), displayMetrics());
    }

    public int getDimensionPixelOffset(int index, int defValue) {
        if (!hasValue(index) || getType(index) != TypedValue.TYPE_DIMENSION) return defValue;
        return (int) TypedValue.complexToDimension(rawData(index), displayMetrics());
    }

    public int getDimensionPixelSize(int index, int defValue) {
        if (!hasValue(index) || getType(index) != TypedValue.TYPE_DIMENSION) return defValue;
        return TypedValue.complexToDimensionPixelSize(rawData(index), displayMetrics());
    }

    private int rawData(int index) {
        if (index < 0 || index >= this.mLength || this.mData == null) return 0;
        int base = index * 6;
        return base + 1 < this.mData.length ? this.mData[base + 1] : 0;
    }

    private DisplayMetrics displayMetrics() {
        if (this.mResources != null) return this.mResources.getDisplayMetrics();
        DisplayMetrics dm = new DisplayMetrics();
        dm.density = android.content.VmContext.density();
        dm.scaledDensity = android.content.VmContext.scaledDensity();
        dm.densityDpi = android.content.VmContext.densityDpi();
        dm.xdpi = android.content.VmContext.xdpi();
        dm.ydpi = android.content.VmContext.ydpi();
        return dm;
    }

    public int getLayoutDimension(int index, int defValue) {
        if (!hasValue(index)) return defValue;
        int type = getType(index);
        if (type >= TypedValue.TYPE_INT_DEC && type <= TypedValue.TYPE_INT_BOOLEAN) {
            return rawData(index);
        }
        if (type == TypedValue.TYPE_DIMENSION) {
            return TypedValue.complexToDimensionPixelSize(rawData(index), displayMetrics());
        }
        return defValue;
    }

    public int getLayoutDimension(int index, String name) {
        return getLayoutDimension(index, -1);
    }

    public float getFraction(int index, int base, int pbase, float defValue) {
        return getFloat(index, defValue);
    }

    public int getType(int index) {
        if (index < 0 || index >= this.mLength || this.mData == null) return TypedValue.TYPE_NULL;
        int base = index * 6;
        if (base + 1 >= this.mData.length) return TypedValue.TYPE_NULL;
        return this.mData[base];
    }

    public boolean getValue(int index, TypedValue outValue) {
        if (index < 0 || index >= this.mLength || this.mData == null) return false;
        int base = index * 6;
        if (base + 1 >= this.mData.length) return false;
        int type = this.mData[base];
        int data = this.mData[base + 1];
        if (type == TypedValue.TYPE_NULL) return false;
        if (outValue != null) {
            outValue.type = type;
            if (type == TypedValue.TYPE_STRING) {
                outValue.string = (this.mStrings != null && data >= 0
                        && data < this.mStrings.length) ? this.mStrings[data] : null;
                outValue.data = 0;
            } else {
                outValue.string = null;
                outValue.data = data;
            }
            if (type == TypedValue.TYPE_REFERENCE) {
                outValue.resourceId = data;
            }
        }
        return true;
    }

    public TypedValue peekValue(int index) {
        // AOSP：合法下标恒返回 TypedValue；属性未在主题/样式链解析到值时
        // type=TYPE_NULL（不是 null）。ConstraintLayout.LayoutParams 等按
        // “peekValue(...).type” 读取，返回 null 会 NPE（generateLayoutParams
        // 失败后退化 LinearLayout$LayoutParams，约束属性全部丢失）。
        if (index < 0 || index >= this.mLength) return null;
        TypedValue tv = new TypedValue();
        getValue(index, tv);
        return tv;
    }

    public CharSequence[] getTextArray(int index) {
        Object v = getValueOrNull(index);
        return v instanceof CharSequence[] ? (CharSequence[]) v : null;
    }

    public String[] getStringArray(int index) {
        CharSequence[] cs = getTextArray(index);
        if (cs == null) return null;
        String[] out = new String[cs.length];
        for (int i = 0; i < cs.length; i++) {
            out[i] = cs[i] != null ? cs[i].toString() : null;
        }
        return out;
    }

    public int[] getIntArray(int index) {
        Object v = getValueOrNull(index);
        return v instanceof int[] ? (int[]) v : null;
    }

    public boolean hasValue(int index) {
        return index >= 0 && index < this.mLength && this.mRsrcs[index] != 0;
    }

    public Drawable getDrawable(int index) {
        // 资源缝后置：返回 null（AOSP 无资源同值口径）。
        return null;
    }

    public CharSequence getChangingConfigurations() {
        return null;
    }

    public void recycle() {
        this.mRecycled = true;
    }

    public boolean getRecycled() {
        return this.mRecycled;
    }

    @Override
    public String toString() {
        return "TypedArray{" + this.mLength + " attrs}";
    }

    private Object getValueOrNull(int index) {
        if (index < 0 || index >= this.mLength || this.mData == null) return null;
        // 数据布局（简化缝）：每 6 槽一个属性（type,data,...）；type=TYPE_STRING 时
        // data 为字符串表下标（表由资源缝装入 mStrings）。
        int base = index * 6;
        if (base + 1 >= this.mData.length) return null;
        int type = this.mData[base];
        int data = this.mData[base + 1];
        switch (type) {
            case TypedValue.TYPE_STRING:
                return this.mStrings != null && data >= 0 && data < this.mStrings.length
                        ? this.mStrings[data] : null;
            case TypedValue.TYPE_FLOAT:
                return Float.valueOf(Float.intBitsToFloat(data));
            case TypedValue.TYPE_NULL:
                return null;
            default:
                return Integer.valueOf(data);
        }
    }

    String[] mStrings;
}
