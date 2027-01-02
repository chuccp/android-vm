package java.nio;

// 生成补源（sun-compat）：java.nio.DirectByteBuffer——mmap/direct 缓冲数据面
// （OpenJDK 形态：FileChannel.map 的落点类；core/builtins_io.cc FCNativeMap
// 经构造器 (long,int,Object) 例化，address = 映射地址）。
// 数据面按 Buffer.address 绝对地址字节访问（jdk.internal.misc.Unsafe
// getByte(long)/putByte(long,byte) 地址形缝，core/builtins_unsafe.cc），
// 字节序由 ByteBuffer.order 契约承接；bulk get/put 走 ByteBuffer
// 对 get()/put(byte) 的循环面（自动承接）。
class DirectByteBuffer extends MappedByteBuffer {

    DirectByteBuffer(long addr, int cap, Object ob) {
        // 初始态同 JDK：mark=-1 / position=0 / limit=cap / capacity=cap
        //（此前 pos=cap 使新建直接缓冲区不可写：put 即 BufferOverflowException）
        super(-1, 0, cap, cap);
        this.address = addr;
    }

    @Override public boolean isDirect() { return true; }
    @Override public boolean isReadOnly() { return false; }

    // ---- 单字节绝对地址访问（地址形 Unsafe 缝）----
    private byte byteAt(int i) {
        return UNSAFE.getByte(address + i);
    }

    private void setByteAt(int i, byte b) {
        UNSAFE.putByte(address + i, b);
    }

    @Override public byte get() {
        return byteAt(nextGetIndex());
    }

    @Override public byte get(int i) {
        return byteAt(checkIndex(i));
    }

    @Override public ByteBuffer put(byte b) {
        setByteAt(nextPutIndex(), b);
        return this;
    }

    @Override public ByteBuffer put(int i, byte b) {
        setByteAt(checkIndex(i), b);
        return this;
    }

    @Override public ByteBuffer slice() {
        DirectByteBuffer b = new DirectByteBuffer(address + position(), remaining(), null);
        b.order(order());
        return b;
    }

    @Override public ByteBuffer slice(int index, int length) {
        checkIndex(index, length);
        DirectByteBuffer b = new DirectByteBuffer(address + index, length, null);
        b.order(order());
        return b;
    }

    @Override public ByteBuffer duplicate() {
        DirectByteBuffer b = new DirectByteBuffer(address, capacity(), null);
        b.limit(limit());
        b.position(position());
        b.order(order());
        return b;
    }

    @Override public ByteBuffer asReadOnlyBuffer() {
        throw new UnsupportedOperationException("read-only direct view");
    }

    @Override public ByteBuffer compact() {
        int rem = remaining();
        for (int i = 0; i < rem; i++) {
            setByteAt(i, byteAt(position() + i));
        }
        position(rem);
        limit(capacity());
        return this;
    }

    @Override public CharBuffer asCharBuffer() { return new ViewCharBuffer(this); }

    @Override public ShortBuffer asShortBuffer() { return new ShortBuffer(this); }

    @Override public IntBuffer asIntBuffer() { return new IntBuffer(this); }

    @Override public LongBuffer asLongBuffer() { return new LongBuffer(this); }

    @Override public FloatBuffer asFloatBuffer() { return new FloatBuffer(this); }

    @Override public DoubleBuffer asDoubleBuffer() { return new DoubleBuffer(this); }

    private static UnsupportedOperationException uoe() {
        return new UnsupportedOperationException("view surface");
    }
}
