package android.telephony;

/**
 * Guest 侧 android.telephony.NetworkScanRequest（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class NetworkScanRequest implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int SCAN_TYPE_ONE_SHOT = 0;
    public static final int SCAN_TYPE_PERIODIC = 1;

    public NetworkScanRequest() {
    }

    public NetworkScanRequest(int a0, android.telephony.RadioAccessSpecifier[] a1, int a2, int a3, boolean a4, int a5, java.util.ArrayList a6) {
    }

    public int getScanType() {
        return 0;
    }

    public int getSearchPeriodicity() {
        return 0;
    }

    public int getMaxSearchTime() {
        return 0;
    }

    public boolean getIncrementalResults() {
        return false;
    }

    public int getIncrementalResultsPeriodicity() {
        return 0;
    }

    public android.telephony.RadioAccessSpecifier[] getSpecifiers() {
        return null;
    }

    public java.util.ArrayList getPlmns() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }
}
