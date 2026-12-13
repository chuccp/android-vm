package java.nio;

/**
 * Guest 侧 java.nio.Buffer（lib owner）。
 *
 * <p>只保留位置/界限状态与直连地址。{@code address} 是直连缓冲区的本机地址，
 * 名字与类型（J）是 C++ 侧契约：GLES 的 glReadPixels 与 JNI 的
 * NewDirectByteBuffer 都按 "address"/"J" 在这个类链上取地址。
 */
public abstract class Buffer {

    /** 本机地址（0 表示非直连）。 */
    long address;

    int capacity;
    int position;
    int limit;
    int mark = -1;

    Buffer(int capacity) {
        this.capacity = capacity;
        this.limit = capacity;
    }

    public final int capacity() {
        return capacity;
    }

    public final int position() {
        return position;
    }

    public final Buffer position(int newPosition) {
        if (newPosition < 0 || newPosition > limit) {
            throw new IllegalArgumentException("position out of range");
        }
        position = newPosition;
        if (mark > position) mark = -1;
        return this;
    }

    public final int limit() {
        return limit;
    }

    public final Buffer limit(int newLimit) {
        if (newLimit < 0 || newLimit > capacity) {
            throw new IllegalArgumentException("limit out of range");
        }
        limit = newLimit;
        if (position > limit) position = limit;
        if (mark > limit) mark = -1;
        return this;
    }

    public final int remaining() {
        return limit - position;
    }

    public final boolean hasRemaining() {
        return position < limit;
    }

    public final Buffer clear() {
        position = 0;
        limit = capacity;
        mark = -1;
        return this;
    }

    public final Buffer flip() {
        limit = position;
        position = 0;
        mark = -1;
        return this;
    }

    public final Buffer rewind() {
        position = 0;
        mark = -1;
        return this;
    }

    public final Buffer mark() {
        mark = position;
        return this;
    }

    public final Buffer reset() {
        if (mark < 0) throw new IllegalStateException("mark not set");
        position = mark;
        return this;
    }

    public boolean isDirect() {
        return address != 0;
    }

    public boolean isReadOnly() {
        return false;
    }

    public boolean hasArray() {
        return false;
    }

    public Object array() {
        throw new UnsupportedOperationException("no backing array");
    }

    public int arrayOffset() {
        throw new UnsupportedOperationException("no backing array");
    }
}
