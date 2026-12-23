package java.nio;

// 生成补源（sun-compat）：java.nio.ByteBuffer（OpenJDK 布局：byte[] hb + int offset
// （Buffer：mark/position/limit/capacity/address）；implements Comparable<ByteBuffer>）。
// P0 翻转：内建空骨架已删——解除对 lib NIO（Buffer/MappedByteBuffer/DirectByteBuffer
// 链）的遮蔽；InMemoryDexClassLoader buffer 读取接缝按 hb/offset/position 字段取
// 窗口（core/builtins.cc ExtractDexBytes）。堆操作面（wrap/get/put）按 hb 实现；
// 视图/字节序面为 UOE 桩（Direct/MappedByteBuffer 子类各自实现）。
public abstract class ByteBuffer extends Buffer implements Comparable<ByteBuffer> {

    /** 直接缓冲区（VM intrinsic：mmap 匿名区 + DirectByteBuffer 数据面）。 */
    public static native ByteBuffer allocateDirect(int capacity);

    final byte[] hb;
    final int offset;
    boolean isReadOnly;
    ByteOrder byteOrder = ByteOrder.BIG_ENDIAN;

    ByteBuffer(int mark, int pos, int lim, int cap, byte[] hb, int offset, Object ob) {
        super(mark, pos, lim, cap);
        this.hb = hb;
        this.offset = offset;
    }

    public static ByteBuffer allocate(int capacity) {
        if (capacity < 0)
            throw new IllegalArgumentException();
        return new HeapByteBuffer(capacity, capacity);
    }

    public static ByteBuffer wrap(byte[] array) {
        return wrap(array, 0, array.length);
    }

    public static ByteBuffer wrap(byte[] array, int offset, int length) {
        try {
            return new HeapByteBuffer(array, offset, length);
        } catch (IllegalArgumentException x) {
            throw new IndexOutOfBoundsException();
        }
    }

    public abstract ByteBuffer slice();

    public ByteBuffer slice(int index, int length) {
        throw new UnsupportedOperationException("slice(index,length)");
    }

    public abstract ByteBuffer duplicate();

    public abstract ByteBuffer asReadOnlyBuffer();

    public abstract byte get();

    public abstract byte get(int index);

    public abstract ByteBuffer put(byte b);

    public abstract ByteBuffer put(int index, byte b);

    public ByteBuffer get(byte[] dst, int offset, int length) {
        checkBounds(offset, length, dst.length);
        if (length > remaining())
            throw new BufferUnderflowException();
        int end = offset + length;
        for (int i = offset; i < end; i++)
            dst[i] = get();
        return this;
    }

    public ByteBuffer get(byte[] dst) {
        return get(dst, 0, dst.length);
    }

    public ByteBuffer put(ByteBuffer src) {
        if (src == this)
            throw new IllegalArgumentException();
        int n = src.remaining();
        if (n > remaining())
            throw new BufferOverflowException();
        for (int i = 0; i < n; i++)
            put(src.get());
        return this;
    }

    public ByteBuffer put(byte[] src, int offset, int length) {
        checkBounds(offset, length, src.length);
        if (length > remaining()) {
            android.util.Log.d("NestVmBuf", "put[] overflow cls=" + getClass().getName() + " len=" + length + " off=" + offset + " pos=" + position() + " lim=" + limit() + " rem=" + remaining() + " cap=" + capacity());
            throw new BufferOverflowException();
        }
        int end = offset + length;
        int __sp = position();
        int __sl = limit();
        try {
            for (int i = offset; i < end; i++)
                put(src[i]);
        } catch (BufferOverflowException __e) {
            android.util.Log.d("NestVmBuf", "put[] mid overflow cls=" + getClass().getName()
                    + " len=" + length + " startPos=" + __sp + " startLim=" + __sl
                    + " nowPos=" + position() + " nowLim=" + limit() + " cap=" + capacity()
                    + " thread=" + Thread.currentThread().getName());
            throw __e;
        }
        return this;
    }

    public ByteBuffer put(byte[] src) {
        return put(src, 0, src.length);
    }

    public final boolean hasArray() {
        return (hb != null) && !isReadOnly;
    }

    public final byte[] array() {
        if (hb == null)
            throw new UnsupportedOperationException();
        if (isReadOnly)
            throw new ReadOnlyBufferException();
        return hb;
    }

    public final int arrayOffset() {
        if (hb == null)
            throw new UnsupportedOperationException();
        return offset;
    }

    public abstract ByteBuffer compact();

    public abstract boolean isDirect();

    @Override
    public String toString() {
        return getClass().getName() + "[pos=" + position() + " lim=" + limit() + " cap=" + capacity() + "]";
    }

    @Override
    public int hashCode() {
        int h = 1;
        int p = position();
        for (int i = limit() - 1; i >= p; i--)
            h = 31 * h + (int) get(i);
        return h;
    }

    @Override
    public boolean equals(Object ob) {
        if (this == ob)
            return true;
        if (!(ob instanceof ByteBuffer))
            return false;
        ByteBuffer that = (ByteBuffer) ob;
        if (this.remaining() != that.remaining())
            return false;
        int p = this.position();
        int q = that.position();
        for (int i = this.limit() - 1, j = that.limit() - 1; i >= p; i--, j--) {
            byte v1 = this.get(i);
            byte v2 = that.get(j);
            if (v1 != v2)
                return false;
        }
        return true;
    }

    public int compareTo(ByteBuffer that) {
        int n = this.position() + Math.min(this.remaining(), that.remaining());
        for (int i = this.position(), j = that.position(); i < n; i++, j++) {
            int v1 = this.get(i);
            int v2 = that.get(j);
            if (v1 == v2)
                continue;
            return (v1 < v2) ? -1 : 1;
        }
        return this.remaining() - that.remaining();
    }

    public final ByteOrder order() {
        return byteOrder;
    }

    public ByteBuffer order(ByteOrder bo) {
        if (bo == null) throw new NullPointerException("order");
        byteOrder = bo;
        return this;
    }

    protected final boolean littleEndian() {
        return byteOrder == ByteOrder.LITTLE_ENDIAN;
    }

    @Override
    Object base() {
        return hb;
    }

    public final char getChar() {
        return getChar(nextGetIndex(2));
    }

    public final char getChar(int index) {
        checkIndex(index, 2);
        return (char) (littleEndian()
                ? (get(index) & 0xff) | ((get(index + 1) & 0xff) << 8)
                : ((get(index) & 0xff) << 8) | (get(index + 1) & 0xff));
    }

    public final ByteBuffer putChar(char value) {
        return putChar(nextPutIndex(2), value);
    }

    public final ByteBuffer putChar(int index, char value) {
        checkIndex(index, 2);
        if (littleEndian()) {
            put(index, (byte) value);
            put(index + 1, (byte) (value >> 8));
        } else {
            put(index, (byte) (value >> 8));
            put(index + 1, (byte) value);
        }
        return this;
    }

    public abstract CharBuffer asCharBuffer();

    public final short getShort() {
        return getShort(nextGetIndex(2));
    }

    public final short getShort(int index) {
        return (short) getChar(index);
    }

    public final ByteBuffer putShort(short value) {
        return putShort(nextPutIndex(2), value);
    }

    public final ByteBuffer putShort(int index, short value) {
        return putChar(index, (char) value);
    }

    public abstract ShortBuffer asShortBuffer();

    public final int getInt() {
        return getInt(nextGetIndex(4));
    }

    public final int getInt(int index) {
        checkIndex(index, 4);
        if (littleEndian()) {
            return (get(index) & 0xff) | ((get(index + 1) & 0xff) << 8)
                    | ((get(index + 2) & 0xff) << 16) | ((get(index + 3) & 0xff) << 24);
        }
        return ((get(index) & 0xff) << 24) | ((get(index + 1) & 0xff) << 16)
                | ((get(index + 2) & 0xff) << 8) | (get(index + 3) & 0xff);
    }

    public final ByteBuffer putInt(int value) {
        return putInt(nextPutIndex(4), value);
    }

    public final ByteBuffer putInt(int index, int value) {
        checkIndex(index, 4);
        if (littleEndian()) {
            put(index, (byte) value);
            put(index + 1, (byte) (value >> 8));
            put(index + 2, (byte) (value >> 16));
            put(index + 3, (byte) (value >> 24));
        } else {
            put(index, (byte) (value >> 24));
            put(index + 1, (byte) (value >> 16));
            put(index + 2, (byte) (value >> 8));
            put(index + 3, (byte) value);
        }
        return this;
    }

    public abstract IntBuffer asIntBuffer();

    public final long getLong() {
        return getLong(nextGetIndex(8));
    }

    public final long getLong(int index) {
        checkIndex(index, 8);
        long value = 0;
        if (littleEndian()) {
            for (int i = 7; i >= 0; i--)
                value = (value << 8) | (get(index + i) & 0xffL);
        } else {
            for (int i = 0; i < 8; i++)
                value = (value << 8) | (get(index + i) & 0xffL);
        }
        return value;
    }

    public final ByteBuffer putLong(long value) {
        return putLong(nextPutIndex(8), value);
    }

    public final ByteBuffer putLong(int index, long value) {
        checkIndex(index, 8);
        if (littleEndian()) {
            for (int i = 0; i < 8; i++) {
                put(index + i, (byte) value);
                value >>= 8;
            }
        } else {
            for (int i = 7; i >= 0; i--) {
                put(index + i, (byte) value);
                value >>= 8;
            }
        }
        return this;
    }

    public abstract LongBuffer asLongBuffer();

    public final float getFloat() {
        return Float.intBitsToFloat(getInt());
    }

    public final float getFloat(int index) {
        return Float.intBitsToFloat(getInt(index));
    }

    public final ByteBuffer putFloat(float value) {
        return putInt(Float.floatToRawIntBits(value));
    }

    public final ByteBuffer putFloat(int index, float value) {
        return putInt(index, Float.floatToRawIntBits(value));
    }

    public abstract FloatBuffer asFloatBuffer();

    public final double getDouble() {
        return Double.longBitsToDouble(getLong());
    }

    public final double getDouble(int index) {
        return Double.longBitsToDouble(getLong(index));
    }

    public final ByteBuffer putDouble(double value) {
        return putLong(Double.doubleToRawLongBits(value));
    }

    public final ByteBuffer putDouble(int index, double value) {
        return putLong(index, Double.doubleToRawLongBits(value));
    }

    public abstract DoubleBuffer asDoubleBuffer();

    // 堆 buffer 最小实现（wrap/allocate 落点；hb 全量 + 窗口语义）
    private static final class HeapByteBuffer extends ByteBuffer {
        HeapByteBuffer(byte[] buf, int off, int len) {
            super(-1, off, off + len, buf.length, buf, 0, null);
        }

        HeapByteBuffer(int cap, int lim) {
            super(-1, 0, lim, cap, new byte[cap], 0, null);
        }

        @Override public byte get() {
            return hb[offset + nextGetIndex()];
        }

        @Override public byte get(int i) {
            return hb[offset + checkIndex(i)];
        }

        @Override public ByteBuffer put(byte b) {
            hb[offset + nextPutIndex()] = b;
            return this;
        }

        @Override public ByteBuffer put(int i, byte b) {
            hb[offset + checkIndex(i)] = b;
            return this;
        }

        @Override public ByteBuffer slice() {
            HeapByteBuffer b = new HeapByteBuffer(hb, offset + position(), remaining());
            b.byteOrder = byteOrder;
            return b;
        }

        @Override public ByteBuffer slice(int index, int length) {
            checkIndex(index, length);
            HeapByteBuffer b = new HeapByteBuffer(hb, offset + index, length);
            b.byteOrder = byteOrder;
            return b;
        }

        @Override public ByteBuffer duplicate() {
            HeapByteBuffer b = new HeapByteBuffer(hb, offset, capacity());
            b.limit(limit());
            b.position(position());
            b.byteOrder = byteOrder;
            return b;
        }

        @Override public ByteBuffer asReadOnlyBuffer() {
            HeapByteBuffer b = new HeapByteBuffer(hb, offset, capacity());
            b.limit(limit());
            b.position(position());
            b.isReadOnly = true;
            b.byteOrder = byteOrder;
            return b;
        }

        @Override public boolean isDirect() {
            return false;
        }

        @Override public boolean isReadOnly() {
            return isReadOnly;
        }

        @Override public ByteBuffer compact() {
            int rem = remaining();
            if (rem > 0)
                System.arraycopy(hb, offset + position(), hb, offset, rem);
            position(rem);
            limit(capacity());
            return this;
        }

        @Override public CharBuffer asCharBuffer() { throw uoe(); }

        @Override public ShortBuffer asShortBuffer() { return new ShortBuffer(this); }

        @Override public IntBuffer asIntBuffer() { return new IntBuffer(this); }

        @Override public LongBuffer asLongBuffer() { return new LongBuffer(this); }

        @Override public FloatBuffer asFloatBuffer() { return new FloatBuffer(this); }

        @Override public DoubleBuffer asDoubleBuffer() { return new DoubleBuffer(this); }

        private static UnsupportedOperationException uoe() {
            return new UnsupportedOperationException("view surface");
        }
    }
}
