package java.nio;

/** ShortBuffer 视图面（ByteBuffer.asShortBuffer() 落点；共享底层字节存储，独立 position/limit）。 */
public final class ShortBuffer extends Buffer implements Comparable<ShortBuffer> {

    private final ByteBuffer src;
    private final int base;
    private ByteOrder order = ByteOrder.BIG_ENDIAN;

    ShortBuffer(ByteBuffer source) {
        super(-1, 0, source.remaining() / 2, source.remaining() / 2);
        this.order = source.order();
        this.src = source.duplicate();
        this.base = source.position();
        this.address = this.src.address == 0 ? 0 : this.src.address + this.base;
        this.src.order(this.order);
    }

    private ShortBuffer(ByteBuffer src, int base, int cap) {
        super(-1, 0, cap, cap);
        this.src = src;
        this.base = base;
        this.order = src.order();
        this.address = src.address == 0 ? 0 : src.address + base;
    }

    public final ByteOrder order() {
        return order;
    }

    public final ShortBuffer order(ByteOrder bo) {
        if (bo == null) throw new NullPointerException("order");
        order = bo;
        src.order(bo);
        return this;
    }

    private int idx(int i) {
        return base + i * 2;
    }

    @Override Object base() { return src; }

    @Override public boolean isReadOnly() { return src.isReadOnly(); }
    @Override public boolean hasArray() { return false; }
    @Override public Object array() { throw new UnsupportedOperationException(); }
    @Override public int arrayOffset() { throw new UnsupportedOperationException(); }
    @Override public boolean isDirect() { return src.isDirect(); }

    @Override public ShortBuffer slice() {
        return new ShortBuffer(src, base + position() * 2, remaining());
    }

    @Override public ShortBuffer duplicate() {
        ShortBuffer b = new ShortBuffer(src, base, capacity());
        b.limit(limit());
        b.position(position());
        b.order = order;
        return b;
    }

    public ShortBuffer asReadOnlyBuffer() {
        return duplicate();
    }

    public short get() {
        return src.order(order).getShort(idx(nextGetIndex()));
    }

    public short get(int index) {
        return src.order(order).getShort(idx(checkIndex(index)));
    }

    public ShortBuffer get(short[] dst, int offset, int length) {
        checkBounds(offset, length, dst.length);
        if (length > remaining()) throw new BufferUnderflowException();
        for (int i = 0; i < length; i++) dst[offset + i] = get();
        return this;
    }

    public ShortBuffer get(short[] dst) {
        return get(dst, 0, dst.length);
    }

    public ShortBuffer put(short value) {
        src.order(order).putShort(idx(nextPutIndex()), value);
        return this;
    }

    public ShortBuffer put(int index, short value) {
        src.order(order).putShort(idx(checkIndex(index)), value);
        return this;
    }

    public ShortBuffer put(ShortBuffer source) {
        if (source == this) throw new IllegalArgumentException();
        int n = source.remaining();
        if (n > remaining()) throw new BufferOverflowException();
        for (int i = 0; i < n; i++) put(source.get());
        return this;
    }

    public ShortBuffer put(short[] srcArr, int offset, int length) {
        checkBounds(offset, length, srcArr.length);
        if (length > remaining()) throw new BufferOverflowException();
        for (int i = 0; i < length; i++) put(srcArr[offset + i]);
        return this;
    }

    public final ShortBuffer put(short[] srcArr) {
        return put(srcArr, 0, srcArr.length);
    }

    public final ShortBuffer compact() {
        int rem = remaining();
        for (int i = 0; i < rem; i++) put(i, get(position() + i));
        position(rem);
        limit(capacity());
        return this;
    }

    public int compareTo(ShortBuffer that) {
        int n = Math.min(remaining(), that.remaining());
        for (int k = 0; k < n; k++) {
            int i = position() + k, j = that.position() + k;
            int cmp = Short.compare(get(i), that.get(j));
            if (cmp != 0) return cmp;
        }
        return remaining() - that.remaining();
    }

    @Override public String toString() {
        return getClass().getName() + "[pos=" + position() + " lim=" + limit() + " cap=" + capacity() + "]";
    }
}
