package java.nio;

/**
 * Guest 侧 java.nio.ByteBuffer（lib owner）。
 *
 * <p>{@code allocateDirect} 是 VM native 面（匿名 mmap + DirectByteBuffer），
 * 逐字节读写由 {@link DirectByteBuffer} 的本机字节缝实现。
 */
public abstract class ByteBuffer extends Buffer {

    ByteBuffer(int capacity) {
        super(capacity);
    }

    public static native ByteBuffer allocateDirect(int capacity);

    /** AOSP 同形：堆缓冲区在本 VM 里同样落在直连实现上（无堆内数组）。 */
    public static ByteBuffer allocate(int capacity) {
        return allocateDirect(capacity);
    }

    public static ByteBuffer wrap(byte[] array) {
        ByteBuffer buffer = allocateDirect(array.length);
        for (int i = 0; i < array.length; i++) buffer.put(i, array[i]);
        return buffer;
    }

    public abstract byte get(int index);

    public abstract ByteBuffer put(int index, byte value);

    public byte get() {
        if (position >= limit) throw new java.nio.BufferUnderflowException();
        return get(position++);
    }

    public ByteBuffer put(byte value) {
        if (position >= limit) throw new java.nio.BufferOverflowException();
        put(position++, value);
        return this;
    }

    public ByteBuffer put(byte[] source) {
        for (byte value : source) put(value);
        return this;
    }

    public ByteBuffer put(byte[] source, int offset, int length) {
        for (int i = 0; i < length; i++) put(source[offset + i]);
        return this;
    }

    public ByteBuffer get(byte[] destination, int offset, int length) {
        for (int i = 0; i < length; i++) destination[offset + i] = get();
        return this;
    }

    public ByteBuffer get(byte[] destination) {
        return get(destination, 0, destination.length);
    }

    @Override
    public boolean isDirect() {
        return address != 0;
    }
}
