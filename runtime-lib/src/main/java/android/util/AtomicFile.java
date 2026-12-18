package android.util;

/**
 * Guest 侧 android.util.AtomicFile（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AtomicFile {

    public AtomicFile() {
    }

    public AtomicFile(java.io.File a0) {
    }

    public java.io.File getBaseFile() {
        return null;
    }

    public void delete() {
    }

    public java.io.FileOutputStream startWrite() {
        return null;
    }

    public void finishWrite(java.io.FileOutputStream a0) {
    }

    public void failWrite(java.io.FileOutputStream a0) {
    }

    public java.io.FileInputStream openRead() {
        return null;
    }

    public long getLastModifiedTime() {
        return 0L;
    }

    public byte[] readFully() {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }
}
