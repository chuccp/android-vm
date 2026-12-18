package android.nfc;

/**
 * Guest 侧 android.nfc.Tag（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class Tag implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public Tag() {
    }

    public byte[] getId() {
        return null;
    }

    public java.lang.String[] getTechList() {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
