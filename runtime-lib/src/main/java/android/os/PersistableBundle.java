package android.os;

/**
 * Guest 侧 android.os.PersistableBundle（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class PersistableBundle extends android.os.BaseBundle implements java.lang.Cloneable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final android.os.PersistableBundle EMPTY = null;

    public PersistableBundle() {
    }

    public PersistableBundle(int a0) {
    }

    public PersistableBundle(android.os.PersistableBundle a0) {
    }

    public java.lang.Object clone() {
        return null;
    }

    public android.os.PersistableBundle deepCopy() {
        return null;
    }

    public void putPersistableBundle(java.lang.String a0, android.os.PersistableBundle a1) {
    }

    public android.os.PersistableBundle getPersistableBundle(java.lang.String a0) {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public java.lang.String toString() {
        return null;
    }

    public void writeToStream(java.io.OutputStream a0) {
    }

    public static android.os.PersistableBundle readFromStream(java.io.InputStream a0) {
        return null;
    }
}
