package android.telephony;

/**
 * Guest 侧 android.telephony.CellInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class CellInfo implements android.os.Parcelable {

    public static final int CONNECTION_NONE = 0;
    public static final int CONNECTION_PRIMARY_SERVING = 1;
    public static final int CONNECTION_SECONDARY_SERVING = 2;
    public static final int CONNECTION_UNKNOWN = 2147483647;
    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int UNAVAILABLE = 2147483647;
    public static final long UNAVAILABLE_LONG = 9223372036854775807L;

    public CellInfo() {
    }

    public boolean isRegistered() {
        return false;
    }

    public long getTimestampMillis() {
        return 0L;
    }

    public long getTimeStamp() {
        return 0L;
    }

    public android.telephony.CellIdentity getCellIdentity() {
        return null;
    }

    public android.telephony.CellSignalStrength getCellSignalStrength() {
        return null;
    }

    public int getCellConnectionStatus() {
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

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
