package java.nio;

/** CharBuffer view over a ByteBuffer's byte storage (shared content, independent position/limit). */
final class ViewCharBuffer extends CharBuffer {

    private final ByteBuffer src;
    private final int base;
    private ByteOrder byteOrder;

    ViewCharBuffer(ByteBuffer source) {
        super(-1, 0, source.remaining() / 2, source.remaining() / 2);
        this.byteOrder = source.order();
        this.src = source.duplicate();
        this.base = source.position();
        this.address = this.src.address == 0 ? 0 : this.src.address + this.base;
        this.src.order(this.byteOrder);
    }

    private ViewCharBuffer(ByteBuffer src, int base, int cap, ByteOrder order) {
        super(-1, 0, cap, cap);
        this.src = src;
        this.base = base;
        this.byteOrder = order;
        this.address = src.address == 0 ? 0 : src.address + base;
    }

    private int idx(int i) {
        return base + i * 2;
    }

    @Override
    public ByteOrder order() {
        return byteOrder;
    }

    public CharBuffer order(ByteOrder bo) {
        if (bo == null) throw new NullPointerException("order");
        byteOrder = bo;
        src.order(bo);
        return this;
    }

    @Override
    public boolean isReadOnly() {
        return src.isReadOnly();
    }

    @Override
    public boolean isDirect() {
        return src.isDirect();
    }

    @Override
    public char get() {
        return src.order(byteOrder).getChar(idx(nextGetIndex()));
    }

    @Override
    public char get(int index) {
        return src.order(byteOrder).getChar(idx(checkIndex(index)));
    }

    @Override
    char getUnchecked(int index) {
        return src.order(byteOrder).getChar(idx(index));
    }

    @Override
    public CharBuffer put(char c) {
        src.order(byteOrder).putChar(idx(nextPutIndex()), c);
        return this;
    }

    @Override
    public CharBuffer put(int index, char c) {
        src.order(byteOrder).putChar(idx(checkIndex(index)), c);
        return this;
    }

    @Override
    public CharBuffer slice() {
        return new ViewCharBuffer(src, base + position() * 2, remaining(), byteOrder);
    }

    @Override
    public CharBuffer slice(int index, int length) {
        checkIndex(index, length);
        return new ViewCharBuffer(src, base + index * 2, length, byteOrder);
    }

    @Override
    public CharBuffer duplicate() {
        ViewCharBuffer b = new ViewCharBuffer(src, base, capacity(), byteOrder);
        b.limit(limit());
        b.position(position());
        return b;
    }

    @Override
    public CharBuffer asReadOnlyBuffer() {
        return duplicate();
    }

    @Override
    public CharBuffer compact() {
        int rem = remaining();
        for (int i = 0; i < rem; i++) put(i, get(position() + i));
        position(rem);
        limit(capacity());
        return this;
    }

    @Override
    String toString(int start, int end) {
        StringBuilder sb = new StringBuilder(end - start);
        for (int i = start; i < end; i++) sb.append(get(i));
        return sb.toString();
    }
}
