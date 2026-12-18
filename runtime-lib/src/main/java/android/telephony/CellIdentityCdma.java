package android.telephony;

/**
 * Guest 侧 android.telephony.CellIdentityCdma（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CellIdentityCdma extends android.telephony.CellIdentity {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public CellIdentityCdma() {
    }

    public int getNetworkId() {
        return 0;
    }

    public int getSystemId() {
        return 0;
    }

    public int getBasestationId() {
        return 0;
    }

    public int getLongitude() {
        return 0;
    }

    public int getLatitude() {
        return 0;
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

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
