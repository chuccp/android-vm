package android.os;

/**
 * Guest 侧 android.os.MemoryFile（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class MemoryFile {

    public MemoryFile() {
    }

    public MemoryFile(java.lang.String a0, int a1) {
    }

    public void close() {
    }

    public int length() {
        return 0;
    }

    public boolean isPurgingAllowed() {
        return false;
    }

    public boolean allowPurging(boolean a0) {
        return false;
    }

    public java.io.InputStream getInputStream() {
        return null;
    }

    public java.io.OutputStream getOutputStream() {
        return null;
    }

    public int readBytes(byte[] a0, int a1, int a2, int a3) {
        return 0;
    }

    public void writeBytes(byte[] a0, int a1, int a2, int a3) {
    }
}
