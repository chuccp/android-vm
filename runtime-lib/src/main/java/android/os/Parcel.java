package android.os;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.FileDescriptor;
import java.io.ObjectInputStream;
import java.io.ObjectOutputStream;
import java.io.Serializable;
import java.lang.reflect.Array;
import java.lang.reflect.Field;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

import android.text.TextUtils;
import android.util.ArrayMap;
import android.util.Size;
import android.util.SizeF;
import android.util.SparseArray;
import android.util.SparseBooleanArray;

/**
 * 数据打包载体（AOSP android.os.Parcel 公开面）。
 *
 * <p>实现口径：**真实字节序列化**（AOSP 语义），不再是进程内引用传递。
 *
 * <ul>
 *   <li>内部是小端字节缓冲 + 读写游标；{@link #dataSize()} / {@link #dataAvail()} /
 *       {@link #dataPosition()} 都是字节口径（与 AOSP 一致）。</li>
 *   <li>Parcelable 面按 AOSP 协议：写出「类名 + writeToParcel」，读回时用
 *       {@link Class#forName(String, boolean, ClassLoader)} 取类的
 *       {@code public static CREATOR} 字段重建；支持
 *       {@link Parcelable.ClassLoaderCreator}。缺 CREATOR 抛
 *       {@link BadParcelableException}（AOSP 行为）。</li>
 *   <li>{@link #writeValue(Object)} / {@link #readValue(ClassLoader)} 使用 AOSP 的
 *       VAL_* 类型标签。</li>
 *   <li>{@link #marshall()} / {@link #unmarshall(byte[], int, int)} 可用：字节流可
 *       落盘、可跨进程/跨重启重建（这是本实现替换旧「引用传递」骨架的核心原因）。</li>
 *   <li>binder / fd 族（writeStrongBinder/writeFileDescriptor 等）本 VM 没有 binder
 *       与真实 fd 传递通道，仍是显式缺口（抛 UnsupportedOperationException）。</li>
 * </ul>
 *
 * <p>越界读取按 AOSP 的宽容口径返回默认值（基本型 0 / 引用 null）；结构非法的长度
 * （与剩余字节数明显不符、未知类型标签）抛 {@link BadParcelableException} /
 * {@link RuntimeException}，与 AOSP「宁可抛异常也不静默产出错误对象」一致。
 */
public final class Parcel {

    // ---- AOSP Parcel VAL_* 类型标签（writeValue/readValue 协议）----

    private static final int VAL_NULL = 0;
    private static final int VAL_STRING = 1;
    private static final int VAL_INTEGER = 2;
    private static final int VAL_MAP = 3;
    private static final int VAL_PARCELABLE = 4;
    private static final int VAL_SHORT = 5;
    private static final int VAL_LONG = 6;
    private static final int VAL_FLOAT = 7;
    private static final int VAL_DOUBLE = 8;
    private static final int VAL_BOOLEAN = 9;
    private static final int VAL_CHARSEQUENCE = 10;
    private static final int VAL_LIST = 11;
    private static final int VAL_SPARSEARRAY = 12;
    private static final int VAL_BYTEARRAY = 13;
    private static final int VAL_STRINGARRAY = 14;
    private static final int VAL_IBINDER = 15;
    private static final int VAL_PARCELABLEARRAY = 16;
    private static final int VAL_OBJECTARRAY = 17;
    private static final int VAL_INTARRAY = 18;
    private static final int VAL_LONGARRAY = 19;
    private static final int VAL_BYTE = 20;
    private static final int VAL_SIZE = 21;
    private static final int VAL_SIZEF = 22;
    private static final int VAL_BUNDLE = 23;
    private static final int VAL_PARCELABLEARRAYLIST = 25;
    private static final int VAL_BOOLEANARRAY = 26;
    private static final int VAL_CHARARRAY = 27;
    private static final int VAL_CHARSEQUENCEARRAY = 28;
    private static final int VAL_FLOATARRAY = 29;
    private static final int VAL_DOUBLEARRAY = 30;
    private static final int VAL_SERIALIZABLE = 31;
    private static final int VAL_SPARSEBOOLEANARRAY = 32;

    // ---- AOSP Parcel 异常协议码 ----

    public static final int EX_SECURITY = -1;
    public static final int EX_BAD_PARCELABLE = -2;
    public static final int EX_ILLEGAL_ARGUMENT = -3;
    public static final int EX_NULL_POINTER = -4;
    public static final int EX_ILLEGAL_STATE = -5;
    public static final int EX_NETWORK_MAIN_THREAD = -6;
    public static final int EX_UNSUPPORTED_OPERATION = -7;
    public static final int EX_SERVICE_SPECIFIC = -8;
    public static final int EX_PARCELABLE = -9;
    public static final int EX_TRANSACTION_FAILED = -129;

    private static final Object sPoolLock = new Object();
    private static Parcel sPool;

    private byte[] mData;
    private int mDataPos;
    private int mDataSize;

    private Parcel() {
        mData = new byte[128];
        mDataPos = 0;
        mDataSize = 0;
    }

    public static Parcel obtain() {
        synchronized (sPoolLock) {
            if (sPool != null) {
                Parcel p = sPool;
                sPool = null;
                p.recycleThis();
                return p;
            }
        }
        return new Parcel();
    }

    public void recycle() {
        synchronized (sPoolLock) {
            if (sPool == null) {
                recycleThis();
                sPool = this;
            }
        }
    }

    /** 复用时保留的缓冲上限；超出即释放，避免单次大 parcel 永久钉住内存。 */
    private static final int MAX_RETAINED_DATA = 256 * 1024;

    private void recycleThis() {
        mDataPos = 0;
        mDataSize = 0;
        if (mData.length > MAX_RETAINED_DATA) {
            mData = new byte[128];
        }
    }

    // ---- 缓冲/游标 ----

    private void ensure(int extra) {
        long need = (long) mDataPos + (long) extra;
        if (need <= mData.length) return;
        if (need > Integer.MAX_VALUE - 8) {
            throw new BadParcelableException("Parcel: buffer overflow, need=" + need);
        }
        int cap = mData.length;
        while (cap < need) {
            int grown = cap + (cap >> 1) + 32;
            if (grown <= cap) {
                throw new BadParcelableException("Parcel: buffer overflow, need=" + need);
            }
            cap = grown;
        }
        byte[] nd = new byte[cap];
        System.arraycopy(mData, 0, nd, 0, mDataSize);
        mData = nd;
    }

    private void commitPos() {
        if (mDataPos > mDataSize) mDataSize = mDataPos;
    }

    private void putByte(int b) {
        ensure(1);
        mData[mDataPos++] = (byte) b;
        commitPos();
    }

    private void putBytes(byte[] src, int off, int len) {
        if (len <= 0) return;
        ensure(len);
        System.arraycopy(src, off, mData, mDataPos, len);
        mDataPos += len;
        commitPos();
    }

    private void putInt(int v) {
        ensure(4);
        mData[mDataPos++] = (byte) v;
        mData[mDataPos++] = (byte) (v >>> 8);
        mData[mDataPos++] = (byte) (v >>> 16);
        mData[mDataPos++] = (byte) (v >>> 24);
        commitPos();
    }

    private void putIntAt(int pos, int v) {
        mData[pos] = (byte) v;
        mData[pos + 1] = (byte) (v >>> 8);
        mData[pos + 2] = (byte) (v >>> 16);
        mData[pos + 3] = (byte) (v >>> 24);
    }

    private void putLong(long v) {
        putInt((int) v);
        putInt((int) (v >>> 32));
    }

    private boolean has(int n) {
        return mDataPos + n <= mDataSize;
    }

    private int getByte() {
        if (!has(1)) {
            mDataPos = mDataSize;
            return 0;
        }
        return mData[mDataPos++] & 0xFF;
    }

    private int getInt() {
        if (!has(4)) {
            mDataPos = mDataSize;
            return 0;
        }
        int v = (mData[mDataPos] & 0xFF)
                | ((mData[mDataPos + 1] & 0xFF) << 8)
                | ((mData[mDataPos + 2] & 0xFF) << 16)
                | ((mData[mDataPos + 3] & 0xFF) << 24);
        mDataPos += 4;
        return v;
    }

    private long getLong() {
        long lo = getInt() & 0xFFFFFFFFL;
        long hi = getInt() & 0xFFFFFFFFL;
        return (hi << 32) | lo;
    }

    // ---- 位置面（字节口径，与 AOSP 一致）----

    public int dataSize() {
        return mDataSize;
    }

    public int dataAvail() {
        int avail = mDataSize - mDataPos;
        return avail > 0 ? avail : 0;
    }

    public int dataPosition() {
        return mDataPos;
    }

    public int dataCapacity() {
        return mData.length;
    }

    public void setDataCapacity(int size) {
        if (size <= mData.length) return;
        byte[] nd = new byte[size];
        System.arraycopy(mData, 0, nd, 0, mDataSize);
        mData = nd;
    }

    /**
     * AOSP 口径：位置可越过当前数据尾（后续写入会扩展数据）；越过段的字节补零，
     * 读取越界返回默认值。负位置按 0 处理。
     */
    public void setDataPosition(int pos) {
        if (pos < 0) pos = 0;
        if (pos > mData.length) {
            int saved = mDataPos;
            mDataPos = pos;
            ensure(0);
            mDataPos = saved;
        }
        if (pos > mDataSize) {
            java.util.Arrays.fill(mData, mDataSize, pos, (byte) 0);
            mDataSize = pos;
        }
        mDataPos = pos;
    }

    /** AOSP appendFrom：把 src 的 [offset, offset+count) 字节追加到本 Parcel 数据尾部。 */
    public void appendFrom(Parcel src, int offset, int count) {
        if (src == null || offset < 0 || count < 0 || offset + count > src.mDataSize) {
            throw new BadParcelableException("Parcel: appendFrom out of range, offset=" + offset
                    + " count=" + count + " srcSize=" + (src == null ? -1 : src.mDataSize));
        }
        if (count == 0) return;
        int savedPos = mDataPos;
        mDataPos = mDataSize;
        ensure(count);
        System.arraycopy(src.mData, offset, mData, mDataPos, count);
        mDataPos += count;
        commitPos();
        mDataPos = savedPos;
    }

    // ---- 基本型 ----

    public void writeByte(byte value) {
        putByte(value);
    }

    public byte readByte() {
        return (byte) getByte();
    }

    /** AOSP 口径：boolean 写 int32（0/1）。 */
    public void writeBoolean(boolean value) {
        putInt(value ? 1 : 0);
    }

    public boolean readBoolean() {
        return getInt() != 0;
    }

    public void writeInt(int value) {
        putInt(value);
    }

    public int readInt() {
        return getInt();
    }

    public void writeLong(long value) {
        putLong(value);
    }

    public long readLong() {
        return getLong();
    }

    public void writeFloat(float value) {
        putInt(Float.floatToRawIntBits(value));
    }

    public float readFloat() {
        return Float.intBitsToFloat(getInt());
    }

    public void writeDouble(double value) {
        putLong(Double.doubleToRawLongBits(value));
    }

    public double readDouble() {
        return Double.longBitsToDouble(getLong());
    }

    // ---- String（AOSP writeString16：int32 字符数 + UTF-16 码元；null = -1）----

    public void writeString(String value) {
        if (value == null) {
            putInt(-1);
            return;
        }
        int n = value.length();
        putInt(n);
        ensure(n * 2);
        for (int i = 0; i < n; i++) {
            char c = value.charAt(i);
            mData[mDataPos++] = (byte) (c & 0xFF);
            mData[mDataPos++] = (byte) ((c >>> 8) & 0xFF);
        }
        commitPos();
    }

    public String readString() {
        if (!has(4)) {
            // 越界：连长度前缀都不存在，按「引用默认值 null」返回（不产出空串）。
            mDataPos = mDataSize;
            return null;
        }
        int n = getInt();
        if (n < 0) return null;
        if ((long) n * 2L > (long) dataAvail()) {
            throw new BadParcelableException("Parcel: string length " + n
                    + " exceeds available " + dataAvail() + " bytes");
        }
        char[] cs = new char[n];
        for (int i = 0; i < n; i++) {
            int lo = getByte();
            int hi = getByte();
            cs[i] = (char) ((hi << 8) | lo);
        }
        return new String(cs);
    }

    public void writeCharSequence(CharSequence value) {
        TextUtils.writeToParcel(value, this, 0);
    }

    public CharSequence readCharSequence() {
        return TextUtils.CHAR_SEQUENCE_CREATOR.createFromParcel(this);
    }

    // ---- 数组面 ----

    /**
     * 读取数组长度并校验：-1 表示 null；其余值必须满足「元素数 × 单元素最小字节数
     * ≤ 剩余字节」，否则数据已损坏，抛 BadParcelableException 而不是分配巨大数组。
     */
    private int readArrayLength(String what, int elemSize) {
        if (!has(4)) {
            // 越界：按 null（-1）返回，与引用默认值口径一致。
            mDataPos = mDataSize;
            return -1;
        }
        int n = getInt();
        if (n < 0) return -1;
        if ((long) n * (long) elemSize > (long) dataAvail()) {
            throw new BadParcelableException("Parcel: " + what + " length " + n
                    + " exceeds available " + dataAvail() + " bytes");
        }
        return n;
    }

    public void writeByteArray(byte[] b) {
        if (b == null) {
            putInt(-1);
            return;
        }
        putInt(b.length);
        putBytes(b, 0, b.length);
    }

    public void writeByteArray(byte[] b, int offset, int len) {
        if (b == null) {
            putInt(-1);
            return;
        }
        putInt(len);
        putBytes(b, offset, len);
    }

    public byte[] createByteArray() {
        int n = readArrayLength("byte[]", 1);
        if (n < 0) return null;
        byte[] out = new byte[n];
        System.arraycopy(mData, mDataPos, out, 0, n);
        mDataPos += n;
        return out;
    }

    public void readByteArray(byte[] dst) {
        readByteArray(dst, 0, dst == null ? 0 : dst.length);
    }

    public void readByteArray(byte[] dst, int dstOffset, int length) {
        int n = getInt();
        if (n < 0 || dst == null) return;
        if (n > dataAvail()) {
            throw new BadParcelableException("Parcel: byte[] length " + n
                    + " exceeds available " + dataAvail() + " bytes");
        }
        int copy = Math.min(n, length);
        System.arraycopy(mData, mDataPos, dst, dstOffset, copy);
        mDataPos += n;
    }

    public void writeBooleanArray(boolean[] b) {
        if (b == null) {
            putInt(-1);
            return;
        }
        putInt(b.length);
        ensure(b.length);
        for (int i = 0; i < b.length; i++) {
            mData[mDataPos++] = (byte) (b[i] ? 1 : 0);
        }
        commitPos();
    }

    public boolean[] createBooleanArray() {
        int n = readArrayLength("boolean[]", 1);
        if (n < 0) return null;
        boolean[] out = new boolean[n];
        for (int i = 0; i < n; i++) out[i] = getByte() != 0;
        return out;
    }

    public void readBooleanArray(boolean[] dst) {
        int n = getInt();
        if (n < 0 || dst == null) return;
        for (int i = 0; i < n; i++) {
            boolean v = getByte() != 0;
            if (i < dst.length) dst[i] = v;
        }
    }

    public void writeCharArray(char[] b) {
        if (b == null) {
            putInt(-1);
            return;
        }
        putInt(b.length);
        ensure(b.length * 2);
        for (int i = 0; i < b.length; i++) {
            char c = b[i];
            mData[mDataPos++] = (byte) (c & 0xFF);
            mData[mDataPos++] = (byte) ((c >>> 8) & 0xFF);
        }
        commitPos();
    }

    public char[] createCharArray() {
        int n = readArrayLength("char[]", 2);
        if (n < 0) return null;
        char[] out = new char[n];
        for (int i = 0; i < n; i++) {
            int lo = getByte();
            int hi = getByte();
            out[i] = (char) ((hi << 8) | lo);
        }
        return out;
    }

    public void readCharArray(char[] dst) {
        int n = getInt();
        if (n < 0 || dst == null) return;
        for (int i = 0; i < n; i++) {
            int lo = getByte();
            int hi = getByte();
            if (i < dst.length) dst[i] = (char) ((hi << 8) | lo);
        }
    }

    public void writeIntArray(int[] b) {
        if (b == null) {
            putInt(-1);
            return;
        }
        putInt(b.length);
        for (int i = 0; i < b.length; i++) putInt(b[i]);
    }

    public int[] createIntArray() {
        int n = readArrayLength("int[]", 4);
        if (n < 0) return null;
        int[] out = new int[n];
        for (int i = 0; i < n; i++) out[i] = getInt();
        return out;
    }

    public void readIntArray(int[] dst) {
        int n = getInt();
        if (n < 0 || dst == null) return;
        for (int i = 0; i < n; i++) {
            int v = getInt();
            if (i < dst.length) dst[i] = v;
        }
    }

    public void writeLongArray(long[] b) {
        if (b == null) {
            putInt(-1);
            return;
        }
        putInt(b.length);
        for (int i = 0; i < b.length; i++) putLong(b[i]);
    }

    public long[] createLongArray() {
        int n = readArrayLength("long[]", 8);
        if (n < 0) return null;
        long[] out = new long[n];
        for (int i = 0; i < n; i++) out[i] = getLong();
        return out;
    }

    public void readLongArray(long[] dst) {
        int n = getInt();
        if (n < 0 || dst == null) return;
        for (int i = 0; i < n; i++) {
            long v = getLong();
            if (i < dst.length) dst[i] = v;
        }
    }

    public void writeFloatArray(float[] b) {
        if (b == null) {
            putInt(-1);
            return;
        }
        putInt(b.length);
        for (int i = 0; i < b.length; i++) putInt(Float.floatToRawIntBits(b[i]));
    }

    public float[] createFloatArray() {
        int n = readArrayLength("float[]", 4);
        if (n < 0) return null;
        float[] out = new float[n];
        for (int i = 0; i < n; i++) out[i] = Float.intBitsToFloat(getInt());
        return out;
    }

    public void readFloatArray(float[] dst) {
        int n = getInt();
        if (n < 0 || dst == null) return;
        for (int i = 0; i < n; i++) {
            float v = Float.intBitsToFloat(getInt());
            if (i < dst.length) dst[i] = v;
        }
    }

    public void writeDoubleArray(double[] b) {
        if (b == null) {
            putInt(-1);
            return;
        }
        putInt(b.length);
        for (int i = 0; i < b.length; i++) putLong(Double.doubleToRawLongBits(b[i]));
    }

    public double[] createDoubleArray() {
        int n = readArrayLength("double[]", 8);
        if (n < 0) return null;
        double[] out = new double[n];
        for (int i = 0; i < n; i++) out[i] = Double.longBitsToDouble(getLong());
        return out;
    }

    public void readDoubleArray(double[] dst) {
        int n = getInt();
        if (n < 0 || dst == null) return;
        for (int i = 0; i < n; i++) {
            double v = Double.longBitsToDouble(getLong());
            if (i < dst.length) dst[i] = v;
        }
    }

    public void writeStringArray(String[] b) {
        if (b == null) {
            putInt(-1);
            return;
        }
        putInt(b.length);
        for (int i = 0; i < b.length; i++) writeString(b[i]);
    }

    public String[] createStringArray() {
        int n = readArrayLength("String[]", 4);
        if (n < 0) return null;
        String[] out = new String[n];
        for (int i = 0; i < n; i++) out[i] = readString();
        return out;
    }

    public void readStringArray(String[] dst) {
        int n = getInt();
        if (n < 0 || dst == null) return;
        for (int i = 0; i < n; i++) {
            String s = readString();
            if (i < dst.length) dst[i] = s;
        }
    }

    public void writeCharSequenceArray(CharSequence[] b) {
        if (b == null) {
            putInt(-1);
            return;
        }
        putInt(b.length);
        for (int i = 0; i < b.length; i++) writeCharSequence(b[i]);
    }

    public CharSequence[] createCharSequenceArray() {
        int n = readArrayLength("CharSequence[]", 4);
        if (n < 0) return null;
        CharSequence[] out = new CharSequence[n];
        for (int i = 0; i < n; i++) out[i] = readCharSequence();
        return out;
    }

    public void readCharSequenceArray(CharSequence[] dst) {
        int n = getInt();
        if (n < 0 || dst == null) return;
        for (int i = 0; i < n; i++) {
            CharSequence cs = readCharSequence();
            if (i < dst.length) dst[i] = cs;
        }
    }

    // ---- 容器面 ----

    /** AOSP writeList：int32 元素数（null = -1）+ 逐元素 writeValue。 */
    public void writeList(List<?> value) {
        if (value == null) {
            putInt(-1);
            return;
        }
        int n = value.size();
        putInt(n);
        for (int i = 0; i < n; i++) writeValue(value.get(i));
    }

    public void readList(List<?> outVal, ClassLoader loader) {
        int n = readArrayLength("List", 4);
        if (n < 0) return;
        for (int i = 0; i < n; i++) {
            Object v = readValue(loader);
            if (outVal != null) {
                @SuppressWarnings("unchecked")
                List<Object> dst = (List<Object>) outVal;
                dst.add(v);
            }
        }
    }

    public void writeStringList(List<String> value) {
        if (value == null) {
            putInt(-1);
            return;
        }
        int n = value.size();
        putInt(n);
        for (int i = 0; i < n; i++) writeString(value.get(i));
    }

    public ArrayList<String> createStringArrayList() {
        int n = readArrayLength("StringList", 4);
        if (n < 0) return null;
        ArrayList<String> out = new ArrayList<String>(n);
        for (int i = 0; i < n; i++) out.add(readString());
        return out;
    }

    public void readStringList(List<String> list) {
        int n = getInt();
        if (n < 0) return;
        for (int i = 0; i < n; i++) {
            String s = readString();
            if (list != null) list.add(s);
        }
    }

    public void writeCharSequenceList(List<CharSequence> value) {
        if (value == null) {
            putInt(-1);
            return;
        }
        int n = value.size();
        putInt(n);
        for (int i = 0; i < n; i++) writeCharSequence(value.get(i));
    }

    public ArrayList<CharSequence> createCharSequenceArrayList() {
        int n = readArrayLength("CharSequenceList", 4);
        if (n < 0) return null;
        ArrayList<CharSequence> out = new ArrayList<CharSequence>(n);
        for (int i = 0; i < n; i++) out.add(readCharSequence());
        return out;
    }

    public void readCharSequenceList(List<CharSequence> list) {
        int n = getInt();
        if (n < 0) return;
        for (int i = 0; i < n; i++) {
            CharSequence cs = readCharSequence();
            if (list != null) list.add(cs);
        }
    }

    /** AOSP writeMap：int32 键值对数（null = -1）+ 逐对 writeValue(key)/writeValue(value)。 */
    public void writeMap(Map<?, ?> value) {
        if (value == null) {
            putInt(-1);
            return;
        }
        putInt(value.size());
        for (Map.Entry<?, ?> e : value.entrySet()) {
            writeValue(e.getKey());
            writeValue(e.getValue());
        }
    }

    public void readMap(Map<?, ?> outVal, ClassLoader loader) {
        int n = readArrayLength("Map", 8);
        if (n < 0) return;
        @SuppressWarnings("unchecked")
        Map<Object, Object> dst = (Map<Object, Object>) outVal;
        for (int i = 0; i < n; i++) {
            Object k = readValue(loader);
            Object v = readValue(loader);
            if (dst != null) dst.put(k, v);
        }
    }

    public HashMap readHashMap(ClassLoader loader) {
        int n = readArrayLength("HashMap", 8);
        if (n < 0) return null;
        HashMap out = new HashMap(n);
        for (int i = 0; i < n; i++) {
            Object k = readValue(loader);
            Object v = readValue(loader);
            out.put(k, v);
        }
        return out;
    }

    public void writeArray(Object[] value) {
        if (value == null) {
            putInt(-1);
            return;
        }
        putInt(value.length);
        for (int i = 0; i < value.length; i++) writeValue(value[i]);
    }

    public Object[] readArray(ClassLoader loader) {
        int n = readArrayLength("Object[]", 4);
        if (n < 0) return null;
        Object[] out = new Object[n];
        for (int i = 0; i < n; i++) out[i] = readValue(loader);
        return out;
    }

    public void readArray(Object[] dst, ClassLoader loader) {
        int n = readArrayLength("Object[]", 4);
        if (n < 0) return;
        for (int i = 0; i < n; i++) {
            Object v = readValue(loader);
            if (dst != null && i < dst.length) dst[i] = v;
        }
    }

    public void writeSparseArray(SparseArray<?> value) {
        if (value == null) {
            putInt(-1);
            return;
        }
        int n = value.size();
        putInt(n);
        for (int i = 0; i < n; i++) {
            putInt(value.keyAt(i));
            writeValue(value.valueAt(i));
        }
    }

    @SuppressWarnings("unchecked")
    public <T> SparseArray<T> readSparseArray(ClassLoader loader) {
        int n = readArrayLength("SparseArray", 8);
        if (n < 0) return null;
        SparseArray<T> out = new SparseArray<T>(n);
        for (int i = 0; i < n; i++) {
            int key = getInt();
            T value = (T) readValue(loader);
            out.put(key, value);
        }
        return out;
    }

    public void writeSparseBooleanArray(SparseBooleanArray value) {
        if (value == null) {
            putInt(-1);
            return;
        }
        int n = value.size();
        putInt(n);
        for (int i = 0; i < n; i++) {
            putInt(value.keyAt(i));
            putByte(value.valueAt(i) ? 1 : 0);
        }
    }

    public SparseBooleanArray readSparseBooleanArray() {
        int n = readArrayLength("SparseBooleanArray", 5);
        if (n < 0) return null;
        SparseBooleanArray out = new SparseBooleanArray(n);
        for (int i = 0; i < n; i++) {
            int key = getInt();
            boolean value = getByte() != 0;
            out.put(key, value);
        }
        return out;
    }

    public void writeSize(Size value) {
        if (value == null) {
            putInt(-1);
            return;
        }
        putInt(value.getWidth());
        putInt(value.getHeight());
    }

    public Size readSize() {
        int w = getInt();
        if (w < 0) return null;
        int h = getInt();
        return new Size(w, h);
    }

    // ---- 通用值面（AOSP VAL_* 标签）----

    public void writeValue(Object v) {
        if (v == null) {
            putInt(VAL_NULL);
        } else if (v instanceof String) {
            putInt(VAL_STRING);
            writeString((String) v);
        } else if (v instanceof Integer) {
            putInt(VAL_INTEGER);
            putInt(((Integer) v).intValue());
        } else if (v instanceof Map) {
            putInt(VAL_MAP);
            writeMap((Map<?, ?>) v);
        } else if (v.getClass() == Bundle.class) {
            // 精确类型走 Bundle 专有协议（长度前缀，不经类名反射）；Bundle 子类仍按
            // Parcelable 协议走，保留子类型信息（与 AOSP 语义一致）。
            putInt(VAL_BUNDLE);
            writeBundle((Bundle) v);
        } else if (v instanceof SizeF) {
            putInt(VAL_SIZEF);
            writeSizeF((SizeF) v);
        } else if (v instanceof Parcelable) {
            putInt(VAL_PARCELABLE);
            writeParcelable((Parcelable) v, 0);
        } else if (v instanceof Short) {
            putInt(VAL_SHORT);
            putInt(((Short) v).intValue());
        } else if (v instanceof Long) {
            putInt(VAL_LONG);
            putLong(((Long) v).longValue());
        } else if (v instanceof Float) {
            putInt(VAL_FLOAT);
            putInt(Float.floatToRawIntBits(((Float) v).floatValue()));
        } else if (v instanceof Double) {
            putInt(VAL_DOUBLE);
            putLong(Double.doubleToRawLongBits(((Double) v).doubleValue()));
        } else if (v instanceof Boolean) {
            putInt(VAL_BOOLEAN);
            putInt(((Boolean) v).booleanValue() ? 1 : 0);
        } else if (v instanceof CharSequence) {
            putInt(VAL_CHARSEQUENCE);
            writeCharSequence((CharSequence) v);
        } else if (v instanceof List) {
            putInt(VAL_LIST);
            writeList((List<?>) v);
        } else if (v instanceof SparseArray) {
            putInt(VAL_SPARSEARRAY);
            writeSparseArray((SparseArray<?>) v);
        } else if (v instanceof boolean[]) {
            putInt(VAL_BOOLEANARRAY);
            writeBooleanArray((boolean[]) v);
        } else if (v instanceof byte[]) {
            putInt(VAL_BYTEARRAY);
            writeByteArray((byte[]) v);
        } else if (v instanceof String[]) {
            putInt(VAL_STRINGARRAY);
            writeStringArray((String[]) v);
        } else if (v instanceof CharSequence[]) {
            putInt(VAL_CHARSEQUENCEARRAY);
            writeCharSequenceArray((CharSequence[]) v);
        } else if (v instanceof IBinder) {
            putInt(VAL_IBINDER);
            writeStrongBinder((IBinder) v);
        } else if (v instanceof Parcelable[]) {
            putInt(VAL_PARCELABLEARRAY);
            writeParcelableArray((Parcelable[]) v, 0);
        } else if (v instanceof Object[]) {
            putInt(VAL_OBJECTARRAY);
            writeArray((Object[]) v);
        } else if (v instanceof int[]) {
            putInt(VAL_INTARRAY);
            writeIntArray((int[]) v);
        } else if (v instanceof long[]) {
            putInt(VAL_LONGARRAY);
            writeLongArray((long[]) v);
        } else if (v instanceof Byte) {
            putInt(VAL_BYTE);
            putByte(((Byte) v).byteValue());
        } else if (v instanceof Size) {
            putInt(VAL_SIZE);
            writeSize((Size) v);
        } else if (v instanceof float[]) {
            putInt(VAL_FLOATARRAY);
            writeFloatArray((float[]) v);
        } else if (v instanceof double[]) {
            putInt(VAL_DOUBLEARRAY);
            writeDoubleArray((double[]) v);
        } else if (v instanceof char[]) {
            putInt(VAL_CHARARRAY);
            writeCharArray((char[]) v);
        } else if (v instanceof Serializable) {
            putInt(VAL_SERIALIZABLE);
            writeSerializable((Serializable) v);
        } else if (v instanceof SparseBooleanArray) {
            putInt(VAL_SPARSEBOOLEANARRAY);
            writeSparseBooleanArray((SparseBooleanArray) v);
        } else {
            throw new RuntimeException("Parcel: unable to marshal value " + v.getClass().getName());
        }
    }

    public Object readValue(ClassLoader loader) {
        int type = getInt();
        switch (type) {
            case VAL_NULL:
                return null;
            case VAL_STRING:
                return readString();
            case VAL_INTEGER:
                return Integer.valueOf(getInt());
            case VAL_MAP:
                return readHashMap(loader);
            case VAL_PARCELABLE:
                return readParcelable(loader);
            case VAL_SHORT:
                return Short.valueOf((short) getInt());
            case VAL_LONG:
                return Long.valueOf(getLong());
            case VAL_FLOAT:
                return Float.valueOf(Float.intBitsToFloat(getInt()));
            case VAL_DOUBLE:
                return Double.valueOf(Double.longBitsToDouble(getLong()));
            case VAL_BOOLEAN:
                return Boolean.valueOf(getInt() != 0);
            case VAL_CHARSEQUENCE:
                return readCharSequence();
            case VAL_LIST: {
                ArrayList<Object> l = new ArrayList<Object>();
                readList(l, loader);
                return l;
            }
            case VAL_SPARSEARRAY:
                return readSparseArray(loader);
            case VAL_BYTEARRAY:
                return createByteArray();
            case VAL_STRINGARRAY:
                return createStringArray();
            case VAL_IBINDER:
                return readStrongBinder();
            case VAL_PARCELABLEARRAY:
                return readParcelableArray(loader);
            case VAL_OBJECTARRAY:
                return readArray(loader);
            case VAL_INTARRAY:
                return createIntArray();
            case VAL_LONGARRAY:
                return createLongArray();
            case VAL_BYTE:
                return Byte.valueOf((byte) getByte());
            case VAL_SIZE:
                return readSize();
            case VAL_SIZEF:
                return readSizeF();
            case VAL_BUNDLE:
                return readBundle(loader);
            case VAL_PARCELABLEARRAYLIST:
                return readParcelableArrayList(loader);
            case VAL_BOOLEANARRAY:
                return createBooleanArray();
            case VAL_CHARARRAY:
                return createCharArray();
            case VAL_CHARSEQUENCEARRAY:
                return createCharSequenceArray();
            case VAL_FLOATARRAY:
                return createFloatArray();
            case VAL_DOUBLEARRAY:
                return createDoubleArray();
            case VAL_SERIALIZABLE:
                return readSerializable(loader);
            case VAL_SPARSEBOOLEANARRAY:
                return readSparseBooleanArray();
            default:
                throw new RuntimeException("Parcel: Unmarshalling unknown type code " + type
                        + " at offset " + (dataPosition() - 4));
        }
    }

    // ---- Parcelable 面（AOSP 协议：类名 + CREATOR 重建）----

    public void writeParcelableCreator(Parcelable p) {
        writeString(p.getClass().getName());
    }

    public void writeParcelable(Parcelable p, int parcelableFlags) {
        if (p == null) {
            writeString(null);
            return;
        }
        writeParcelableCreator(p);
        p.writeToParcel(this, parcelableFlags);
    }

    public Parcelable.Creator<?> readParcelableCreator(ClassLoader loader) {
        String name = readString();
        if (name == null) return null;
        ClassLoader cl = loader != null ? loader : Parcel.class.getClassLoader();
        try {
            Class<?> parcelableClass = Class.forName(name, false, cl);
            Field f = parcelableClass.getField("CREATOR");
            f.setAccessible(true);
            Object creator = f.get(null);
            if (creator instanceof Parcelable.Creator) {
                return (Parcelable.Creator<?>) creator;
            }
            throw new BadParcelableException(
                    "Parcelable protocol requires a Parcelable.Creator object called CREATOR on class "
                            + name);
        } catch (BadParcelableException e) {
            throw e;
        } catch (Throwable t) {
            throw new BadParcelableException(
                    "Parcelable protocol requires a Parcelable.Creator object called CREATOR on class "
                            + name + " (" + t + ")", t);
        }
    }

    @SuppressWarnings("unchecked")
    public <T extends Parcelable> T readParcelable(ClassLoader loader) {
        Parcelable.Creator<?> creator = readParcelableCreator(loader);
        if (creator == null) return null;
        if (creator instanceof Parcelable.ClassLoaderCreator) {
            return (T) ((Parcelable.ClassLoaderCreator<?>) creator).createFromParcel(this, loader);
        }
        return (T) creator.createFromParcel(this);
    }

    public void writeParcelableArray(Parcelable[] value, int parcelableFlags) {
        if (value == null) {
            putInt(-1);
            return;
        }
        putInt(value.length);
        for (int i = 0; i < value.length; i++) writeParcelable(value[i], parcelableFlags);
    }

    public Parcelable[] readParcelableArray(ClassLoader loader) {
        int n = readArrayLength("Parcelable[]", 4);
        if (n < 0) return null;
        Parcelable[] out = new Parcelable[n];
        for (int i = 0; i < n; i++) out[i] = readParcelable(loader);
        return out;
    }

    public ArrayList readParcelableArrayList(ClassLoader loader) {
        int n = readArrayLength("ParcelableArrayList", 4);
        if (n < 0) return null;
        ArrayList out = new ArrayList(n);
        for (int i = 0; i < n; i++) out.add(readParcelable(loader));
        return out;
    }

    @SuppressWarnings("unchecked")
    public <T extends Parcelable> List<T> readParcelableList(List<T> list, ClassLoader loader) {
        int n = readArrayLength("ParcelableList", 4);
        if (n == -1) return list;
        for (int i = 0; i < n; i++) {
            T item = (T) readParcelable(loader);
            if (list != null) list.add(item);
        }
        return list;
    }

    // ---- Typed 族（Creator 直连，无类名）----

    public <T extends Parcelable> void writeTypedObject(T val, int parcelableFlags) {
        if (val != null) {
            putInt(1);
            val.writeToParcel(this, parcelableFlags);
        } else {
            putInt(0);
        }
    }

    public <T> T readTypedObject(Parcelable.Creator<T> c) {
        if (getInt() != 0) return c.createFromParcel(this);
        return null;
    }

    public <T extends Parcelable> void writeTypedList(List<T> val) {
        if (val == null) {
            putInt(-1);
            return;
        }
        int n = val.size();
        putInt(n);
        for (int i = 0; i < n; i++) {
            T item = val.get(i);
            if (item != null) {
                item.writeToParcel(this, 0);
            } else {
                // AOSP 经典口径：typed list 不写 null 标记，null 元素由写入方避免。
                throw new BadParcelableException(
                        "Parcel: null element at index " + i + " in typed list");
            }
        }
    }

    public <T> void readTypedList(List<T> list, Parcelable.Creator<T> creator) {
        int n = getInt();
        if (n == -1) return;
        for (int i = 0; i < n; i++) {
            T item = creator.createFromParcel(this);
            if (list != null) list.add(item);
        }
    }

    public <T> ArrayList<T> createTypedArrayList(Parcelable.Creator<T> c) {
        int n = getInt();
        if (n == -1) return null;
        ArrayList<T> out = new ArrayList<T>(n);
        for (int i = 0; i < n; i++) out.add(c.createFromParcel(this));
        return out;
    }

    public <T extends Parcelable> void writeTypedArray(T[] val, int parcelableFlags) {
        if (val == null) {
            putInt(-1);
            return;
        }
        putInt(val.length);
        for (int i = 0; i < val.length; i++) {
            T item = val[i];
            if (item != null) {
                item.writeToParcel(this, parcelableFlags);
            } else {
                throw new BadParcelableException(
                        "Parcel: null element at index " + i + " in typed array");
            }
        }
    }

    public <T> T[] createTypedArray(Parcelable.Creator<T> c) {
        int n = getInt();
        if (n == -1) return null;
        T[] out = c.newArray(n);
        for (int i = 0; i < n; i++) out[i] = c.createFromParcel(this);
        return out;
    }

    // ---- Bundle 面（长度前缀 + Bundle.writeToParcel）----

    public void writeBundle(Bundle value) {
        if (value == null) {
            putInt(-1);
            return;
        }
        int lengthPos = mDataPos;
        putInt(0);
        int start = mDataPos;
        value.writeToParcel(this, 0);
        int end = mDataPos;
        putIntAt(lengthPos, end - start);
    }

    public void writePersistableBundle(PersistableBundle value) {
        writeBundle(value == null ? null : new Bundle());
    }

    public PersistableBundle readPersistableBundle() {
        return readPersistableBundle(null);
    }

    public PersistableBundle readPersistableBundle(ClassLoader loader) {
        readBundle(loader);
        return null;
    }

    public Bundle readBundle() {
        return readBundle(null);
    }

    public Bundle readBundle(ClassLoader loader) {
        int length = getInt();
        if (length < 0) return null;
        int start = mDataPos;
        Bundle bundle = new Bundle(this);
        if (loader != null) bundle.setClassLoader(loader);
        int end = start + length;
        if (end >= start && end <= mDataSize) setDataPosition(end);
        return bundle;
    }

    // ---- Serializable 面（AOSP：类名 + Java 序列化字节）----

    public void writeSerializable(Serializable s) {
        if (s == null) {
            writeString(null);
            return;
        }
        writeString(s.getClass().getName());
        try {
            ByteArrayOutputStream baos = new ByteArrayOutputStream();
            ObjectOutputStream oos = new ObjectOutputStream(baos);
            oos.writeObject(s);
            oos.close();
            writeByteArray(baos.toByteArray());
        } catch (Throwable t) {
            throw new BadParcelableException("Parcel: unable to serialize "
                    + s.getClass().getName() + " (" + t + ")", t);
        }
    }

    public Serializable readSerializable() {
        return readSerializable(null);
    }

    public Serializable readSerializable(ClassLoader loader) {
        String name = readString();
        if (name == null) return null;
        byte[] ser = createByteArray();
        if (ser == null) return null;
        try {
            ObjectInputStream ois = new ObjectInputStream(new ByteArrayInputStream(ser));
            Object obj = ois.readObject();
            ois.close();
            return (Serializable) obj;
        } catch (Throwable t) {
            throw new BadParcelableException("Parcel: unable to deserialize " + name
                    + " (" + t + ")", t);
        }
    }

    // ---- 异常协议面（AOSP：writeNoException 写 int32 0；readException 读码并抛）----

    public void writeNoException() {
        putInt(0);
    }

    public void writeException(Exception e) {
        int code = 0;
        if (e instanceof SecurityException) {
            code = EX_SECURITY;
        } else if (e instanceof BadParcelableException) {
            code = EX_BAD_PARCELABLE;
        } else if (e instanceof IllegalArgumentException) {
            code = EX_ILLEGAL_ARGUMENT;
        } else if (e instanceof NullPointerException) {
            code = EX_NULL_POINTER;
        } else if (e instanceof IllegalStateException) {
            code = EX_ILLEGAL_STATE;
        } else if (e instanceof UnsupportedOperationException) {
            code = EX_UNSUPPORTED_OPERATION;
        }
        putInt(code);
        if (code != 0) writeString(e.getMessage());
    }

    public int readExceptionCode() {
        return getInt();
    }

    public void readException() {
        int code = readExceptionCode();
        if (code != 0) readException(code, null);
    }

    public void readException(int code, String msg) {
        switch (code) {
            case EX_SECURITY:
                throw new SecurityException(msg);
            case EX_BAD_PARCELABLE:
                throw new BadParcelableException(msg);
            case EX_ILLEGAL_ARGUMENT:
                throw new IllegalArgumentException(msg);
            case EX_NULL_POINTER:
                throw new NullPointerException(msg);
            case EX_ILLEGAL_STATE:
                throw new IllegalStateException(msg);
            case EX_UNSUPPORTED_OPERATION:
                throw new UnsupportedOperationException(msg);
            default:
                throw new RuntimeException("Parcel exception code=" + code + " msg=" + msg);
        }
    }

    // ---- 接口令牌面 ----

    public void writeInterfaceToken(String interfaceName) {
        writeString(interfaceName);
        putInt(0); // 调用方 UID 槽位；本 VM 无真实 binder 身份，写 0 占位。
    }

    public void enforceInterface(String interfaceName) {
        String name = readString();
        getInt(); // 消耗 UID 槽位
        if (name != null && !interfaceName.equals(name)) {
            throw new SecurityException("Binder invocation to " + name + " got " + interfaceName);
        }
    }

    // ---- binder / fd 缝面（显式缺口；本 VM 无 binder 与真实 fd 传递通道）----

    public void writeStrongBinder(IBinder binder) {
        throw new UnsupportedOperationException("Parcel binder seam deferred");
    }

    public IBinder readStrongBinder() {
        throw new UnsupportedOperationException("Parcel binder seam deferred");
    }

    public void writeStrongInterface(IInterface intf) {
        throw new UnsupportedOperationException("Parcel binder seam deferred");
    }

    public void writeBinderArray(IBinder[] value) {
        throw new UnsupportedOperationException("Parcel binder seam deferred");
    }

    public IBinder[] createBinderArray() {
        throw new UnsupportedOperationException("Parcel binder seam deferred");
    }

    public void writeBinderList(List<IBinder> value) {
        throw new UnsupportedOperationException("Parcel binder seam deferred");
    }

    public ArrayList<IBinder> createBinderArrayList() {
        throw new UnsupportedOperationException("Parcel binder seam deferred");
    }

    public void writeFileDescriptor(FileDescriptor fd) {
        throw new UnsupportedOperationException("Parcel fd seam deferred");
    }

    public FileDescriptor readFileDescriptor() {
        throw new UnsupportedOperationException("Parcel fd seam deferred");
    }

    // ---- 字节流面（AOSP marshall / unmarshall）----

    /** 返回本 Parcel 全部数据的字节拷贝（[0, dataSize())）。 */
    public byte[] marshall() {
        byte[] out = new byte[mDataSize];
        System.arraycopy(mData, 0, out, 0, mDataSize);
        return out;
    }

    /**
     * AOSP 口径：用给定字节整体替换本 Parcel 数据，并把读游标复位到 0
     * （常见用法：{@code unmarshall(bytes,0,len); setDataPosition(0);}）。
     */
    public void unmarshall(byte[] data, int offset, int length) {
        if (data == null || offset < 0 || length < 0 || offset + length > data.length) {
            throw new BadParcelableException("Parcel: unmarshall out of range, offset=" + offset
                    + " length=" + length + " dataLength=" + (data == null ? -1 : data.length));
        }
        if (length > mData.length) {
            mData = new byte[length];
        }
        System.arraycopy(data, offset, mData, 0, length);
        mDataSize = length;
        mDataPos = 0;
    }

    // ---- 补齐面：API 33+ 类型化重载 / ArrayList / blob / SizeF / 游标守卫 / typed 容器 ----
    //
    // 这些方法此前缺失，被 C++ 侧 api_stubs 以「返回 null / NoOp」补齐——对读写对称的
    // 序列化面而言那是静默丢数据。这里按 AOSP 语义实装；类型不符一律抛
    // BadParcelableException（不静默产出错误对象）。

    private static void checkInstance(Object o, Class<?> clazz, String what) {
        if (o != null && clazz != null && !clazz.isInstance(o)) {
            throw new BadParcelableException("Parcel: bad " + what + ": expected "
                    + clazz.getName() + " but got " + o.getClass().getName());
        }
    }

    @SuppressWarnings("unchecked")
    private static <T> T[] newTypedArray(Class<T> clazz, int n) {
        return (T[]) Array.newInstance(clazz, n);
    }

    // ---- ArrayList 面 ----

    public ArrayList readArrayList(ClassLoader loader) {
        int n = readArrayLength("ArrayList", 4);
        if (n < 0) return null;
        ArrayList out = new ArrayList(n);
        for (int i = 0; i < n; i++) out.add(readValue(loader));
        return out;
    }

    public <T> ArrayList<T> readArrayList(ClassLoader loader, Class<T> clazz) {
        int n = readArrayLength("ArrayList", 4);
        if (n < 0) return null;
        ArrayList<T> out = new ArrayList<T>(n);
        for (int i = 0; i < n; i++) {
            Object v = readValue(loader);
            checkInstance(v, clazz, "ArrayList element");
            out.add(clazz.cast(v));
        }
        return out;
    }

    // ---- 容器面的类型化重载（AOSP API 33+）----

    public <T> T[] readArray(ClassLoader loader, Class<T> clazz) {
        Object[] array = readArray(loader);
        if (array == null) return null;
        T[] out = newTypedArray(clazz, array.length);
        for (int i = 0; i < array.length; i++) {
            checkInstance(array[i], clazz, "array element");
            out[i] = clazz.cast(array[i]);
        }
        return out;
    }

    public <T> void readList(List<T> list, ClassLoader loader, Class<T> clazz) {
        int n = readArrayLength("List", 4);
        if (n < 0) return;
        for (int i = 0; i < n; i++) {
            Object v = readValue(loader);
            checkInstance(v, clazz, "list element");
            if (list != null) list.add(clazz.cast(v));
        }
    }

    public <K, V> void readMap(Map<K, V> outVal, ClassLoader loader, Class<K> kClass, Class<V> vClass) {
        int n = readArrayLength("Map", 8);
        if (n < 0) return;
        for (int i = 0; i < n; i++) {
            Object k = readValue(loader);
            Object v = readValue(loader);
            checkInstance(k, kClass, "map key");
            checkInstance(v, vClass, "map value");
            if (outVal != null) outVal.put(kClass.cast(k), vClass.cast(v));
        }
    }

    public <K, V> HashMap<K, V> readHashMap(ClassLoader loader, Class<K> kClass, Class<V> vClass) {
        int n = readArrayLength("HashMap", 8);
        if (n < 0) return null;
        HashMap<K, V> out = new HashMap<K, V>(n);
        for (int i = 0; i < n; i++) {
            Object k = readValue(loader);
            Object v = readValue(loader);
            checkInstance(k, kClass, "map key");
            checkInstance(v, vClass, "map value");
            out.put(kClass.cast(k), vClass.cast(v));
        }
        return out;
    }

    @SuppressWarnings("unchecked")
    public <T> SparseArray<T> readSparseArray(ClassLoader loader, Class<T> clazz) {
        int n = readArrayLength("SparseArray", 8);
        if (n < 0) return null;
        SparseArray<T> out = new SparseArray<T>(n);
        for (int i = 0; i < n; i++) {
            int key = getInt();
            Object v = readValue(loader);
            checkInstance(v, clazz, "SparseArray value");
            out.put(key, (T) v);
        }
        return out;
    }

    public <T extends Serializable> T readSerializable(ClassLoader loader, Class<T> clazz) {
        Serializable s = readSerializable(loader);
        checkInstance(s, clazz, "serializable");
        return clazz.cast(s);
    }

    // ---- Parcelable 面的类型化重载 ----

    public Parcelable.Creator<?> readParcelableCreator(ClassLoader loader, Class<?> clazz) {
        String name = readString();
        if (name == null) return null;
        ClassLoader cl = loader != null ? loader : Parcel.class.getClassLoader();
        Class<?> parcelableClass;
        try {
            parcelableClass = Class.forName(name, false, cl);
        } catch (Throwable t) {
            throw new BadParcelableException("Parcelable protocol requires a Parcelable.Creator"
                    + " object called CREATOR on class " + name + " (" + t + ")", t);
        }
        if (clazz != null && !clazz.isAssignableFrom(parcelableClass)) {
            throw new BadParcelableException("Parcelable " + name + " is not a subclass of "
                    + clazz.getName());
        }
        try {
            Field f = parcelableClass.getField("CREATOR");
            f.setAccessible(true);
            Object creator = f.get(null);
            if (creator instanceof Parcelable.Creator) {
                return (Parcelable.Creator<?>) creator;
            }
            throw new BadParcelableException("Parcelable protocol requires a Parcelable.Creator"
                    + " object called CREATOR on class " + name);
        } catch (BadParcelableException e) {
            throw e;
        } catch (Throwable t) {
            throw new BadParcelableException("Parcelable protocol requires a Parcelable.Creator"
                    + " object called CREATOR on class " + name + " (" + t + ")", t);
        }
    }

    public <T> T readParcelable(ClassLoader loader, Class<T> clazz) {
        Parcelable p = readParcelable(loader);
        checkInstance(p, clazz, "parcelable");
        return clazz.cast(p);
    }

    public <T> T[] readParcelableArray(ClassLoader loader, Class<T> clazz) {
        Parcelable[] array = readParcelableArray(loader);
        if (array == null) return null;
        T[] out = newTypedArray(clazz, array.length);
        for (int i = 0; i < array.length; i++) {
            checkInstance(array[i], clazz, "parcelable array element");
            out[i] = clazz.cast(array[i]);
        }
        return out;
    }

    @SuppressWarnings("unchecked")
    public <T extends Parcelable> List<T> readParcelableList(List<T> list, ClassLoader loader,
            Class<T> clazz) {
        int n = readArrayLength("ParcelableList", 4);
        if (n == -1) return list;
        for (int i = 0; i < n; i++) {
            Parcelable p = readParcelable(loader);
            checkInstance(p, clazz, "parcelable list element");
            if (list != null) list.add((T) p);
        }
        return list;
    }

    public <T extends Parcelable> void writeParcelableList(List<T> list, int parcelableFlags) {
        if (list == null) {
            putInt(-1);
            return;
        }
        int n = list.size();
        putInt(n);
        for (int i = 0; i < n; i++) writeParcelable(list.get(i), parcelableFlags);
    }

    public <T extends Parcelable> void writeTypedList(List<T> val, int parcelableFlags) {
        if (val == null) {
            putInt(-1);
            return;
        }
        int n = val.size();
        putInt(n);
        for (int i = 0; i < n; i++) {
            T item = val.get(i);
            if (item == null) {
                throw new BadParcelableException(
                        "Parcel: null element at index " + i + " in typed list");
            }
            item.writeToParcel(this, parcelableFlags);
        }
    }

    /**
     * AOSP 口径：按 {@code dst.length} 逐元素重建，**不读长度前缀**——长度由调用方
     * 先 {@link #readInt()} 取得（与 {@link #writeTypedArray} 的写入面对称）。
     */
    public <T> void readTypedArray(T[] dst, Parcelable.Creator<T> c) {
        if (dst == null) return;
        final int n = dst.length;
        for (int i = 0; i < n; i++) dst[i] = c.createFromParcel(this);
    }

    // ---- typed ArrayMap / SparseArray（Creator 直连，无类名）----

    public <T extends Parcelable> void writeTypedArrayMap(ArrayMap<String, T> val,
            int parcelableFlags) {
        if (val == null) {
            putInt(-1);
            return;
        }
        int n = val.size();
        putInt(n);
        for (int i = 0; i < n; i++) {
            writeString(val.keyAt(i));
            T item = val.valueAt(i);
            if (item == null) {
                throw new BadParcelableException(
                        "Parcel: null value at index " + i + " in typed ArrayMap");
            }
            item.writeToParcel(this, parcelableFlags);
        }
    }

    public <T> ArrayMap<String, T> createTypedArrayMap(Parcelable.Creator<T> c) {
        int n = getInt();
        if (n == -1) return null;
        ArrayMap<String, T> out = new ArrayMap<String, T>(n > 0 ? n : 1);
        for (int i = 0; i < n; i++) {
            String key = readString();
            T value = c.createFromParcel(this);
            out.put(key, value);
        }
        return out;
    }

    public <T extends Parcelable> void writeTypedSparseArray(SparseArray<T> val,
            int parcelableFlags) {
        if (val == null) {
            putInt(-1);
            return;
        }
        int n = val.size();
        putInt(n);
        for (int i = 0; i < n; i++) {
            putInt(val.keyAt(i));
            T item = val.valueAt(i);
            if (item == null) {
                throw new BadParcelableException(
                        "Parcel: null value at index " + i + " in typed SparseArray");
            }
            item.writeToParcel(this, parcelableFlags);
        }
    }

    public <T> SparseArray<T> createTypedSparseArray(Parcelable.Creator<T> c) {
        int n = getInt();
        if (n == -1) return null;
        SparseArray<T> out = new SparseArray<T>(n > 0 ? n : 1);
        for (int i = 0; i < n; i++) {
            int key = getInt();
            T value = c.createFromParcel(this);
            out.put(key, value);
        }
        return out;
    }

    // ---- blob 面（AOSP：int32 长度 + 原始字节；null = -1）----

    public void writeBlob(byte[] b) {
        writeBlob(b, 0, (b != null) ? b.length : 0);
    }

    public void writeBlob(byte[] b, int offset, int len) {
        if (b == null) {
            putInt(-1);
            return;
        }
        if (offset < 0 || len < 0 || offset + len > b.length) {
            throw new IllegalArgumentException("Parcel: writeBlob out of range, offset=" + offset
                    + " len=" + len + " length=" + b.length);
        }
        putInt(len);
        putBytes(b, offset, len);
    }

    public byte[] readBlob() {
        int len = getInt();
        if (len < 0) return null;
        if (len > dataAvail()) {
            throw new BadParcelableException("Parcel: blob length " + len
                    + " exceeds available " + dataAvail());
        }
        byte[] out = new byte[len];
        if (len > 0) {
            System.arraycopy(mData, mDataPos, out, 0, len);
            mDataPos += len;
        }
        return out;
    }

    // ---- SizeF 面（null 标记 int + 两个 float 位型）----

    public void writeSizeF(SizeF value) {
        if (value == null) {
            putInt(-1);
            return;
        }
        putInt(0);
        putInt(Float.floatToRawIntBits(value.getWidth()));
        putInt(Float.floatToRawIntBits(value.getHeight()));
    }

    public SizeF readSizeF() {
        int marker = getInt();
        if (marker < 0) return null;
        float w = Float.intBitsToFloat(getInt());
        float h = Float.intBitsToFloat(getInt());
        return new SizeF(w, h);
    }

    // ---- 游标/尺寸守卫 ----

    public void setDataSize(int size) {
        if (size < 0) {
            throw new IllegalArgumentException("Parcel: negative data size " + size);
        }
        if (size > mData.length) {
            byte[] nd = new byte[size];
            System.arraycopy(mData, 0, nd, 0, mDataSize);
            mData = nd;
        }
        if (size > mDataSize) {
            java.util.Arrays.fill(mData, mDataSize, size, (byte) 0);
        }
        mDataSize = size;
    }

    /** AOSP：数据未被消费完即抛 BadParcelableException（binder 收尾校验）。 */
    public void enforceNoDataAvail() {
        int n = dataAvail();
        if (n > 0) {
            throw new BadParcelableException("Parcel data not consumed: " + n + " bytes remaining");
        }
    }

    /** 本 VM 的 Parcel 不承载 fd（fd 族是显式缺口），因此恒为 false。 */
    public boolean hasFileDescriptors() {
        return false;
    }

    public boolean hasFileDescriptors(int offset, int length) {
        return false;
    }

    // ---- binder 读侧：与写侧同为显式缺口 ----

    public void readBinderArray(IBinder[] dst) {
        throw new UnsupportedOperationException("Parcel binder seam deferred");
    }

    public void readBinderList(List<IBinder> list) {
        throw new UnsupportedOperationException("Parcel binder seam deferred");
    }
}
