package android.telephony;

/**
 * Guest 侧 android.telephony.CellIdentity（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class CellIdentity implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public CellIdentity() {
    }

    public int describeContents() {
        return 0;
    }

    public java.lang.CharSequence getOperatorAlphaLong() {
        return null;
    }

    public java.lang.CharSequence getOperatorAlphaShort() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
