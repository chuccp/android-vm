package android.telephony;

/**
 * Guest 侧 android.telephony.CellInfoTdscdma（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CellInfoTdscdma extends android.telephony.CellInfo implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public CellInfoTdscdma() {
    }

    public android.telephony.CellIdentityTdscdma getCellIdentity() {
        return null;
    }

    public android.telephony.CellSignalStrengthTdscdma getCellSignalStrength() {
        return null;
    }

    public int hashCode() {
        return 0;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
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
