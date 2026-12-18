package android.os;

/**
 * Guest 侧 android.os.SharedMemory（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class SharedMemory implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public SharedMemory() {
    }

    public static android.os.SharedMemory create(java.lang.String a0, int a1) {
        return null;
    }

    public static android.os.SharedMemory fromFileDescriptor(android.os.ParcelFileDescriptor a0) {
        return null;
    }

    public boolean setProtect(int a0) {
        return false;
    }

    public int getSize() {
        return 0;
    }

    public java.nio.ByteBuffer mapReadWrite() {
        return null;
    }

    public java.nio.ByteBuffer mapReadOnly() {
        return null;
    }

    public java.nio.ByteBuffer map(int a0, int a1, int a2) {
        return null;
    }

    public static void unmap(java.nio.ByteBuffer a0) {
    }

    public void close() {
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
