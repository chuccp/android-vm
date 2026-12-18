package android.telephony;

/**
 * Guest 侧 android.telephony.CellSignalStrengthNr（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CellSignalStrengthNr extends android.telephony.CellSignalStrength implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public CellSignalStrengthNr() {
    }

    public int getSsRsrp() {
        return 0;
    }

    public int getSsRsrq() {
        return 0;
    }

    public int getSsSinr() {
        return 0;
    }

    public int getCsiRsrp() {
        return 0;
    }

    public int getCsiRsrq() {
        return 0;
    }

    public int getCsiSinr() {
        return 0;
    }

    public int getCsiCqiTableIndex() {
        return 0;
    }

    public java.util.List<java.lang.Integer> getCsiCqiReport() {
        return null;
    }

    public int getTimingAdvanceMicros() {
        return 0;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int getLevel() {
        return 0;
    }

    public int getAsuLevel() {
        return 0;
    }

    public int getDbm() {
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
}
