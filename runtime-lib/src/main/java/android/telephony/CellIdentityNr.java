package android.telephony;

/**
 * Guest 侧 android.telephony.CellIdentityNr（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CellIdentityNr extends android.telephony.CellIdentity {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public CellIdentityNr() {
    }

    public int hashCode() {
        return 0;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public long getNci() {
        return 0L;
    }

    public int getNrarfcn() {
        return 0;
    }

    public int[] getBands() {
        return null;
    }

    public int getPci() {
        return 0;
    }

    public int getTac() {
        return 0;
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

    public java.lang.String toString() {
        return null;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
