package android.util;

/**
 * Guest 侧 android.util.JsonWriter（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class JsonWriter implements java.io.Closeable {

    public JsonWriter() {
    }

    public JsonWriter(java.io.Writer a0) {
    }

    public void setIndent(java.lang.String a0) {
    }

    public void setLenient(boolean a0) {
    }

    public boolean isLenient() {
        return false;
    }

    public android.util.JsonWriter beginArray() {
        return null;
    }

    public android.util.JsonWriter endArray() {
        return null;
    }

    public android.util.JsonWriter beginObject() {
        return null;
    }

    public android.util.JsonWriter endObject() {
        return null;
    }

    public android.util.JsonWriter name(java.lang.String a0) {
        return null;
    }

    public android.util.JsonWriter value(java.lang.String a0) {
        return null;
    }

    public android.util.JsonWriter nullValue() {
        return null;
    }

    public android.util.JsonWriter value(boolean a0) {
        return null;
    }

    public android.util.JsonWriter value(double a0) {
        return null;
    }

    public android.util.JsonWriter value(long a0) {
        return null;
    }

    public android.util.JsonWriter value(java.lang.Number a0) {
        return null;
    }

    public void flush() {
    }

    public void close() {
    }
}
