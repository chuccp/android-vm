package java.nio;

/** DoubleBuffer 视图面（ByteBuffer.asDoubleBuffer() 落点；共享底层字节存储，独立 position/limit）。 */
public final class DoubleBuffer extends Buffer implements Comparable<DoubleBuffer> {

    private final ByteBuffer src;
    private final int base;
    private ByteOrder order = ByteOrder.BIG_ENDIAN;

    DoubleBuffer(ByteBuffer source) {
        super(-1, 0, source.remaining() / 8, source.remaining() / 8);
        this.order = source.order();
        this.src = source.duplicate();
        this.base = source.position();
        this.address = this.src.address == 0 ? 0 : this.src.address + this.base;
        this.src.order(this.order);
    }

    private DoubleBuffer(ByteBuffer src, int base, int cap) {
        super(-1, 0, cap, cap);
        this.src = src;
        this.base = base;
        this.order = src.order();
        this.address = src.address == 0 ? 0 : src.address + base;
    }

    public final ByteOrder order() {
        return order;
    }

    public final DoubleBuffer order(ByteOrder bo) {
        if (bo == null) throw new NullPointerException("order");
        order = bo;
        src.order(bo);
        return this;
    }

    private int idx(int i) {
        return base + i * 8;
    }

    @Override Object base() { return src; }

    @Override public boolean isReadOnly() { return src.isReadOnly(); }
    @Override public boolean hasArray() { return false; }
    @Override public Object array() { throw new UnsupportedOperationException(); }
    @Override public int arrayOffset() { throw new UnsupportedOperationException(); }
    @Override public boolean isDirect() { return src.isDirect(); }

    @Override public DoubleBuffer slice() {
        return new DoubleBuffer(src, base + position() * 8, remaining());
    }

    @Override public DoubleBuffer duplicate() {
        DoubleBuffer b = new DoubleBuffer(src, base, capacity());
        b.limit(limit());
        b.position(position());
        b.order = order;
        return b;
    }

    public DoubleBuffer asReadOnlyBuffer() {
        return duplicate();
    }

    public double get() {
        return src.order(order).getDouble(idx(nextGetIndex()));
    }

    public double get(int index) {
        return src.order(order).getDouble(idx(checkIndex(index)));
    }

    public DoubleBuffer get(double[] dst, int offset, int length) {
        checkBounds(offset, length, dst.length);
        if (length > remaining()) throw new BufferUnderflowException();
        for (int i = 0; i < length; i++) dst[offset + i] = get();
        return this;
    }

    public DoubleBuffer get(double[] dst) {
        return get(dst, 0, dst.length);
    }

    public DoubleBuffer put(double value) {
        src.order(order).putDouble(idx(nextPutIndex()), value);
        return this;
    }

    public DoubleBuffer put(int index, double value) {
        src.order(order).putDouble(idx(checkIndex(index)), value);
        return this;
    }

    public DoubleBuffer put(DoubleBuffer source) {
        if (source == this) throw new IllegalArgumentException();
        int n = source.remaining();
        if (n > remaining()) throw new BufferOverflowException();
        for (int i = 0; i < n; i++) put(source.get());
        return this;
    }

    public DoubleBuffer put(double[] srcArr, int offset, int length) {
        checkBounds(offset, length, srcArr.length);
        if (length > remaining()) throw new BufferOverflowException();
        for (int i = 0; i < length; i++) put(srcArr[offset + i]);
        return this;
    }

    public final DoubleBuffer put(double[] srcArr) {
        return put(srcArr, 0, srcArr.length);
    }

    public final DoubleBuffer compact() {
        int rem = remaining();
        for (int i = 0; i < rem; i++) put(i, get(position() + i));
        position(rem);
        limit(capacity());
        return this;
    }

    public int compareTo(DoubleBuffer that) {
        int n = Math.min(remaining(), that.remaining());
        for (int k = 0; k < n; k++) {
            int i = position() + k, j = that.position() + k;
            int cmp = Double.compare(get(i), that.get(j));
            if (cmp != 0) return cmp;
        }
        return remaining() - that.remaining();
    }

    @Override public String toString() {
        return getClass().getName() + "[pos=" + position() + " lim=" + limit() + " cap=" + capacity() + "]";
    }
}
