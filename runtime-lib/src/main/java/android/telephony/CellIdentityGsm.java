package android.telephony;

/**
 * Guest 侧 android.telephony.CellIdentityGsm（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CellIdentityGsm extends android.telephony.CellIdentity {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public CellIdentityGsm() {
    }

    public int getMcc() {
        return 0;
    }

    public int getMnc() {
        return 0;
    }

    public int getLac() {
        return 0;
    }

    public int getCid() {
        return 0;
    }

    public int getArfcn() {
        return 0;
    }

    public int getBsic() {
        return 0;
    }

    public java.lang.String getMobileNetworkOperator() {
        return null;
    }

    public java.lang.String getMccString() {
        return null;
    }

    public java.lang.String getMncString() {
        return null;
    }

    public java.util.Set<java.lang.String> getAdditionalPlmns() {
        return null;
    }

    public int getPsc() {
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
