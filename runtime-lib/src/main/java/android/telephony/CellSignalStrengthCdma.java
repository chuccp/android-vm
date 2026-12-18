package android.telephony;

/**
 * Guest 侧 android.telephony.CellSignalStrengthCdma（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CellSignalStrengthCdma extends android.telephony.CellSignalStrength implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public CellSignalStrengthCdma() {
    }

    public int getLevel() {
        return 0;
    }

    public int getAsuLevel() {
        return 0;
    }

    public int getCdmaLevel() {
        return 0;
    }

    public int getEvdoLevel() {
        return 0;
    }

    public int getDbm() {
        return 0;
    }

    public int getCdmaDbm() {
        return 0;
    }

    public int getCdmaEcio() {
        return 0;
    }

    public int getEvdoDbm() {
        return 0;
    }

    public int getEvdoEcio() {
        return 0;
    }

    public int getEvdoSnr() {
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

    public int describeContents() {
        return 0;
    }
}
