package android.database;

/**
 * Guest 侧 android.database.CharArrayBuffer（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CharArrayBuffer {

    public char[] data = null;
    public int sizeCopied = 0;

    public CharArrayBuffer() {
    }

    public CharArrayBuffer(int a0) {
    }

    public CharArrayBuffer(char[] a0) {
    }
}
