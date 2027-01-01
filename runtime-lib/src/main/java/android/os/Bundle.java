package android.os;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.Map;
import java.util.Set;

import android.util.Log;
import android.util.Size;
import android.util.SizeF;

/**
 * 键值数据载体（Android 公开面；§31.7 B 档 POJO→lib 形态）。
 *
 * <p>AOSP Bundle/BaseBundle 的 VM 语义收敛面：内存 HashMap 存储 + 类型化
 * put/get 家族。Parcelable/PersistableBundle 面（Parcel 读写）后置——
 * 链上暴露时按同法逐轮补。类型不符按泛型擦除运行时语义抛
 * ClassCastException；getString 等对 null 值返回 null（AOSP 语义）。
 */
public class Bundle implements Cloneable, Parcelable {
    public static final Bundle EMPTY = new Bundle();

    private final HashMap<String, Object> mMap;
    // AOSP BaseBundle.mClassLoader：Parcel 反序列化用的 ClassLoader 槽。
    // 本 VM 的 Bundle 存内存对象（无 Parcel 解包），仅保留 get/set 语义面
    // ——androidx Fragment.instantiate 等在构造 arguments 后设置它。
    private ClassLoader mClassLoader;

    public Bundle() {
        mMap = new HashMap<>();
    }

    public Bundle(int capacity) {
        mMap = new HashMap<>(capacity > 0 ? capacity : 1);
    }

    public Bundle(Bundle from) {
        mMap = (from == null) ? new HashMap<String, Object>() : new HashMap<>(from.mMap);
    }

    public Bundle(Map<String, Object> from) {
        mMap = (from == null) ? new HashMap<String, Object>() : new HashMap<>(from);
    }

    protected Bundle(Parcel parcel) {
        mMap = new HashMap<>();
        if (parcel != null) parcel.readMap(mMap, getClass().getClassLoader());
    }

    // ---- ClassLoader 面（AOSP BaseBundle）----

    public void setClassLoader(ClassLoader loader) {
        mClassLoader = loader;
    }

    public ClassLoader getClassLoader() {
        return mClassLoader;
    }

    // ---- 容量面 ----

    public int size() {
        return mMap.size();
    }

    public boolean isEmpty() {
        return mMap.isEmpty();
    }

    public void clear() {
        mMap.clear();
    }

    public boolean containsKey(String key) {
        return mMap.containsKey(key);
    }

    /** AOSP BaseBundle.get(String)：裸 Object 存取面（androidx Fragment 等使用）。 */
    public Object get(String key) {
        return mMap.get(key);
    }

    public void putValue(String key, Object value) {
        mMap.put(key, value);
    }

    public Object getValue(String key) {
        return mMap.get(key);
    }

    /** AOSP 签名：android.os.Bundle.remove(String) 返回 void（非 Map 语义）。 */
    public void remove(String key) {
        mMap.remove(key);
    }

    public Set<String> keySet() {
        return mMap.keySet();
    }

    public void putAll(Bundle bundle) {
        if (bundle != null) {
            mMap.putAll(bundle.mMap);
        }
    }

    // ---- String / CharSequence ----

    public void putString(String key, String value) {
        mMap.put(key, value);
    }

    public String getString(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (String) o;
    }

    public String getString(String key, String defaultValue) {
        String s = getString(key);
        return (s != null) ? s : defaultValue;
    }

    public void putCharSequence(String key, CharSequence value) {
        mMap.put(key, value);
    }

    public CharSequence getCharSequence(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (CharSequence) o;
    }

    public CharSequence getCharSequence(String key, CharSequence defaultValue) {
        CharSequence s = getCharSequence(key);
        return (s != null) ? s : defaultValue;
    }

    // ---- 基本型 ----

    public void putInt(String key, int value) {
        mMap.put(key, Integer.valueOf(value));
    }

    public int getInt(String key) {
        return getInt(key, 0);
    }

    public int getInt(String key, int defaultValue) {
        Object o = mMap.get(key);
        return (o == null) ? defaultValue : ((Integer) o).intValue();
    }

    public void putLong(String key, long value) {
        mMap.put(key, Long.valueOf(value));
    }

    public long getLong(String key) {
        return getLong(key, 0L);
    }

    public long getLong(String key, long defaultValue) {
        Object o = mMap.get(key);
        return (o == null) ? defaultValue : ((Long) o).longValue();
    }

    public void putShort(String key, short value) {
        mMap.put(key, Short.valueOf(value));
    }

    public short getShort(String key) {
        return getShort(key, (short) 0);
    }

    public short getShort(String key, short defaultValue) {
        Object o = mMap.get(key);
        return (o == null) ? defaultValue : ((Short) o).shortValue();
    }

    public void putFloat(String key, float value) {
        mMap.put(key, Float.valueOf(value));
    }

    public float getFloat(String key) {
        return getFloat(key, 0.0f);
    }

    public float getFloat(String key, float defaultValue) {
        Object o = mMap.get(key);
        return (o == null) ? defaultValue : ((Float) o).floatValue();
    }

    public void putDouble(String key, double value) {
        mMap.put(key, Double.valueOf(value));
    }

    public double getDouble(String key) {
        return getDouble(key, 0.0);
    }

    public double getDouble(String key, double defaultValue) {
        Object o = mMap.get(key);
        return (o == null) ? defaultValue : ((Double) o).doubleValue();
    }

    public void putChar(String key, char value) {
        mMap.put(key, Character.valueOf(value));
    }

    public char getChar(String key) {
        return getChar(key, (char) 0);
    }

    public char getChar(String key, char defaultValue) {
        Object o = mMap.get(key);
        return (o == null) ? defaultValue : ((Character) o).charValue();
    }

    public void putByte(String key, byte value) {
        mMap.put(key, Byte.valueOf(value));
    }

    public byte getByte(String key) {
        return getByte(key, (byte) 0);
    }

    public byte getByte(String key, byte defaultValue) {
        Object o = mMap.get(key);
        return (o == null) ? defaultValue : ((Byte) o).byteValue();
    }

    public void putBoolean(String key, boolean value) {
        mMap.put(key, Boolean.valueOf(value));
    }

    public boolean getBoolean(String key) {
        return getBoolean(key, false);
    }

    public boolean getBoolean(String key, boolean defaultValue) {
        Object o = mMap.get(key);
        return (o == null) ? defaultValue : ((Boolean) o).booleanValue();
    }

    // ---- 数组面 ----

    public void putStringArray(String key, String[] value) {
        mMap.put(key, value);
    }

    public String[] getStringArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (String[]) o;
    }

    public void putCharSequenceArray(String key, CharSequence[] value) {
        mMap.put(key, value);
    }

    public CharSequence[] getCharSequenceArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (CharSequence[]) o;
    }

    public void putIntArray(String key, int[] value) {
        mMap.put(key, value);
    }

    public int[] getIntArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (int[]) o;
    }

    public void putLongArray(String key, long[] value) {
        mMap.put(key, value);
    }

    public long[] getLongArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (long[]) o;
    }

    public void putShortArray(String key, short[] value) {
        mMap.put(key, value);
    }

    public short[] getShortArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (short[]) o;
    }

    public void putFloatArray(String key, float[] value) {
        mMap.put(key, value);
    }

    public float[] getFloatArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (float[]) o;
    }

    public void putDoubleArray(String key, double[] value) {
        mMap.put(key, value);
    }

    public double[] getDoubleArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (double[]) o;
    }

    public void putCharArray(String key, char[] value) {
        mMap.put(key, value);
    }

    public char[] getCharArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (char[]) o;
    }

    public void putByteArray(String key, byte[] value) {
        mMap.put(key, value);
    }

    public byte[] getByteArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (byte[]) o;
    }

    public void putBooleanArray(String key, boolean[] value) {
        mMap.put(key, value);
    }

    public boolean[] getBooleanArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (boolean[]) o;
    }

    // ---- ArrayList 面 ----

    public void putIntegerArrayList(String key, ArrayList<Integer> value) {
        mMap.put(key, value);
    }

    @SuppressWarnings("unchecked")
    public ArrayList<Integer> getIntegerArrayList(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (ArrayList<Integer>) o;
    }

    public void putStringArrayList(String key, ArrayList<String> value) {
        mMap.put(key, value);
    }

    @SuppressWarnings("unchecked")
    public ArrayList<String> getStringArrayList(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (ArrayList<String>) o;
    }

    public void putCharSequenceArrayList(String key, ArrayList<CharSequence> value) {
        mMap.put(key, value);
    }

    @SuppressWarnings("unchecked")
    public ArrayList<CharSequence> getCharSequenceArrayList(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (ArrayList<CharSequence>) o;
    }

    // ---- Bundle 嵌套 ----

    public void putBundle(String key, Bundle value) {
        mMap.put(key, value);
    }

    public Bundle getBundle(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (Bundle) o;
    }

    // ---- Parcelable / Serializable 面（AOSP BaseBundle 公开签名）----

    public void putParcelable(String key, Parcelable value) {
        mMap.put(key, value);
    }

    public Parcelable getParcelable(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (Parcelable) o;
    }

    public void putParcelableArray(String key, Parcelable[] value) {
        mMap.put(key, value);
    }

    @SuppressWarnings("unchecked")
    public <T extends Parcelable> T[] getParcelableArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (T[]) o;
    }

    public void putParcelableArrayList(String key, ArrayList<? extends Parcelable> value) {
        mMap.put(key, value);
    }

    @SuppressWarnings("unchecked")
    public <T extends Parcelable> ArrayList<T> getParcelableArrayList(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (ArrayList<T>) o;
    }

    public <T extends Parcelable> void putSparseParcelableArray(
            String key, android.util.SparseArray<T> value) {
        mMap.put(key, value);
    }

    @SuppressWarnings("unchecked")
    public <T extends Parcelable> android.util.SparseArray<T> getSparseParcelableArray(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (android.util.SparseArray<T>) o;
    }

    public void putSerializable(String key, java.io.Serializable value) {
        mMap.put(key, value);
    }

    public java.io.Serializable getSerializable(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (java.io.Serializable) o;
    }

    // ---- API 33+ 类型化取值（AOSP BaseBundle.get(key, clazz) 语义）----
    //
    // 这些重载此前缺失，被 C++ 侧 api_stubs 以「返回 null」补齐——对 Bundle 而言那是
    // 静默丢数据。这里按 AOSP 实装：类型不符记 warning 并返回默认值（null）。

    private <T> T getChecked(String key, Class<T> clazz) {
        Object o = mMap.get(key);
        if (o == null) return null;
        if (!clazz.isInstance(o)) {
            Log.w("Bundle", "Key " + key + " expected " + clazz.getCanonicalName()
                    + " but value was a " + o.getClass().getCanonicalName()
                    + ".  Returning default value.");
            return null;
        }
        return clazz.cast(o);
    }

    public <T> T getParcelable(String key, Class<T> clazz) {
        return getChecked(key, clazz);
    }

    public <T> T[] getParcelableArray(String key, Class<T> clazz) {
        Object o = mMap.get(key);
        if (o == null) return null;
        if (!(o instanceof Parcelable[])) {
            Log.w("Bundle", "Key " + key + " expected " + clazz.getCanonicalName()
                    + "[] but value was a " + o.getClass().getCanonicalName()
                    + ".  Returning default value.");
            return null;
        }
        Parcelable[] src = (Parcelable[]) o;
        for (Parcelable p : src) {
            if (p != null && !clazz.isInstance(p)) {
                Log.w("Bundle", "Key " + key + " expected " + clazz.getCanonicalName()
                        + "[] but an element was a " + p.getClass().getCanonicalName()
                        + ".  Returning default value.");
                return null;
            }
        }
        @SuppressWarnings("unchecked")
        T[] out = (T[]) java.lang.reflect.Array.newInstance(clazz, src.length);
        for (int i = 0; i < src.length; i++) out[i] = clazz.cast(src[i]);
        return out;
    }

    @SuppressWarnings("unchecked")
    public <T> ArrayList<T> getParcelableArrayList(String key, Class<T> clazz) {
        Object o = mMap.get(key);
        if (o == null) return null;
        if (!(o instanceof ArrayList)) {
            Log.w("Bundle", "Key " + key + " expected ArrayList<" + clazz.getCanonicalName()
                    + "> but value was a " + o.getClass().getCanonicalName()
                    + ".  Returning default value.");
            return null;
        }
        ArrayList<Object> src = (ArrayList<Object>) o;
        for (Object e : src) {
            if (e != null && !clazz.isInstance(e)) {
                Log.w("Bundle", "Key " + key + " expected ArrayList<" + clazz.getCanonicalName()
                        + "> but an element was a " + e.getClass().getCanonicalName()
                        + ".  Returning default value.");
                return null;
            }
        }
        return (ArrayList<T>) src;
    }

    @SuppressWarnings("unchecked")
    public <T> android.util.SparseArray<T> getSparseParcelableArray(String key, Class<T> clazz) {
        Object o = mMap.get(key);
        if (o == null) return null;
        if (!(o instanceof android.util.SparseArray)) {
            Log.w("Bundle", "Key " + key + " expected SparseArray<" + clazz.getCanonicalName()
                    + "> but value was a " + o.getClass().getCanonicalName()
                    + ".  Returning default value.");
            return null;
        }
        android.util.SparseArray<Object> src = (android.util.SparseArray<Object>) o;
        for (int i = 0; i < src.size(); i++) {
            Object v = src.valueAt(i);
            if (v != null && !clazz.isInstance(v)) {
                Log.w("Bundle", "Key " + key + " expected SparseArray<" + clazz.getCanonicalName()
                        + "> but a value was a " + v.getClass().getCanonicalName()
                        + ".  Returning default value.");
                return null;
            }
        }
        return (android.util.SparseArray<T>) src;
    }

    public <T extends java.io.Serializable> T getSerializable(String key, Class<T> clazz) {
        return getChecked(key, clazz);
    }

    // ---- Size / SizeF 面 ----

    public void putSize(String key, Size value) {
        mMap.put(key, value);
    }

    public Size getSize(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (Size) o;
    }

    public void putSizeF(String key, SizeF value) {
        mMap.put(key, value);
    }

    public SizeF getSizeF(String key) {
        Object o = mMap.get(key);
        return (o == null) ? null : (SizeF) o;
    }

    // ---- binder 面：按 AOSP Bundle 的进程内键值语义保存/读取 IBinder ----

    public void putBinder(String key, IBinder value) {
        mMap.put(key, value);
    }

    public IBinder getBinder(String key) {
        Object o = mMap.get(key);
        if (o == null) return null;
        if (o instanceof IBinder) return (IBinder) o;
        typeWarning(key, o, "IBinder", null);
        return null;
    }

    private static void typeWarning(String key, Object value, String className,
                                    ClassCastException castException) {
        // 与 AOSP Bundle.typeWarning 一致：类型不符返回 null；不抛异常。
    }

    /** 本 VM 的 Bundle 不承载 fd，恒为 false。 */
    public boolean hasFileDescriptors() {
        return false;
    }

    /** AOSP：读入的键值整体替换当前内容。 */
    public void readFromParcel(Parcel parcel) {
        mMap.clear();
        if (parcel != null) parcel.readMap(mMap, getClass().getClassLoader());
    }

    /** AOSP deepCopy：Map 复制，嵌套 Bundle 递归深拷贝。 */
    public Bundle deepCopy() {
        Bundle copy = new Bundle();
        for (Map.Entry<String, Object> e : mMap.entrySet()) {
            Object v = e.getValue();
            if (v instanceof Bundle) v = ((Bundle) v).deepCopy();
            copy.mMap.put(e.getKey(), v);
        }
        copy.mClassLoader = mClassLoader;
        return copy;
    }

    // ---- Object 面 ----

    @Override
    public Bundle clone() {
        return new Bundle(this);  // 深拷贝（Map 复制；AOSP clone 语义）
    }

    @Override
    public String toString() {
        return "Bundle" + mMap.toString();
    }

    @Override public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeMap(mMap);
    }

    public static final Parcelable.Creator<Bundle> CREATOR =
            new Parcelable.Creator<Bundle>() {
                @Override public Bundle createFromParcel(Parcel source) {
                    return new Bundle(source);
                }
                @Override public Bundle[] newArray(int size) { return new Bundle[size]; }
            };
}
