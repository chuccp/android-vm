package android.util;

/**
 * Guest 侧 android.util.JsonReader（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class JsonReader implements java.io.Closeable {

    public JsonReader() {
    }

    public JsonReader(java.io.Reader a0) {
    }

    public void setLenient(boolean a0) {
    }

    public boolean isLenient() {
        return false;
    }

    public void beginArray() {
    }

    public void endArray() {
    }

    public void beginObject() {
    }

    public void endObject() {
    }

    public boolean hasNext() {
        return false;
    }

    public android.util.JsonToken peek() {
        return null;
    }

    public java.lang.String nextName() {
        return null;
    }

    public java.lang.String nextString() {
        return null;
    }

    public boolean nextBoolean() {
        return false;
    }

    public void nextNull() {
    }

    public double nextDouble() {
        return 0.0;
    }

    public long nextLong() {
        return 0L;
    }

    public int nextInt() {
        return 0;
    }

    public void close() {
    }

    public void skipValue() {
    }

    public java.lang.String toString() {
        return null;
    }
}
