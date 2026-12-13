package java.nio;

/**
 * Guest 侧 java.nio.DirectByteBuffer（lib owner）。
 *
 * <p>构造器签名 {@code (J I Ljava/lang/Object;)V} 是 C++ 侧契约：
 * lib_object_factory 的 NewDirectByteBufferObject 按此签名建实例。
 * 字节读写是本机地址形缝（nativeGet/nativeSet），不经过堆数组。
 */
public final class DirectByteBuffer extends ByteBuffer {

    public DirectByteBuffer(long address, int capacity, Object attachment) {
        super(capacity);
        this.address = address;
    }

    /** 从本机地址读一个字节（index 相对缓冲区起点）。 */
    public native byte nativeGet(int index);

    /** 向本机地址写一个字节。 */
    public native void nativeSet(int index, byte value);

    @Override
    public byte get(int index) {
        return nativeGet(index);
    }

    @Override
    public ByteBuffer put(int index, byte value) {
        nativeSet(index, value);
        return this;
    }

    @Override
    public boolean isDirect() {
        return true;
    }
}
