package android.telephony;

/**
 * Guest 侧 android.telephony.ServiceState（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ServiceState implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int DUPLEX_MODE_FDD = 1;
    public static final int DUPLEX_MODE_TDD = 2;
    public static final int DUPLEX_MODE_UNKNOWN = 0;
    public static final int STATE_EMERGENCY_ONLY = 2;
    public static final int STATE_IN_SERVICE = 0;
    public static final int STATE_OUT_OF_SERVICE = 1;
    public static final int STATE_POWER_OFF = 3;
    public static final int UNKNOWN_ID = -1;

    public ServiceState() {
    }

    public ServiceState(android.telephony.ServiceState a0) {
    }

    public ServiceState(android.os.Parcel a0) {
    }

    public void copyFrom(android.telephony.ServiceState a0) {
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int describeContents() {
        return 0;
    }

    public int getState() {
        return 0;
    }

    public int getDuplexMode() {
        return 0;
    }

    public int getChannelNumber() {
        return 0;
    }

    public int[] getCellBandwidths() {
        return null;
    }

    public boolean getRoaming() {
        return false;
    }

    public java.lang.String getOperatorAlphaLong() {
        return null;
    }

    public java.lang.String getOperatorAlphaShort() {
        return null;
    }

    public java.lang.String getOperatorNumeric() {
        return null;
    }

    public boolean getIsManualSelection() {
        return false;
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

    public void setStateOutOfService() {
    }

    public void setStateOff() {
    }

    public void setState(int a0) {
    }

    public void setRoaming(boolean a0) {
    }

    public void setOperatorName(java.lang.String a0, java.lang.String a1, java.lang.String a2) {
    }

    public void setIsManualSelection(boolean a0) {
    }

    public int getCdmaNetworkId() {
        return 0;
    }

    public int getCdmaSystemId() {
        return 0;
    }

    public java.util.List getNetworkRegistrationInfoList() {
        return null;
    }

    public boolean isSearching() {
        return false;
    }

    public boolean isUsingNonTerrestrialNetwork() {
        return false;
    }
}
