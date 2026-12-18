package android.telephony;

/**
 * Guest 侧 android.telephony.CellSignalStrengthGsm（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CellSignalStrengthGsm extends android.telephony.CellSignalStrength implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public CellSignalStrengthGsm() {
    }

    public int getLevel() {
        return 0;
    }

    public int getTimingAdvance() {
        return 0;
    }

    public int getDbm() {
        return 0;
    }

    public int getAsuLevel() {
        return 0;
    }

    public int getRssi() {
        return 0;
    }

    public int getBitErrorRate() {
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
