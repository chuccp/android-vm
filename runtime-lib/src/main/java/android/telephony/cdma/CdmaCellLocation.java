package android.telephony.cdma;

/**
 * Guest 侧 android.telephony.cdma.CdmaCellLocation（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class CdmaCellLocation extends android.telephony.CellLocation {

    public CdmaCellLocation() {
    }

    public CdmaCellLocation(android.os.Bundle a0) {
    }

    public int getBaseStationId() {
        return 0;
    }

    public int getBaseStationLatitude() {
        return 0;
    }

    public int getBaseStationLongitude() {
        return 0;
    }

    public int getSystemId() {
        return 0;
    }

    public int getNetworkId() {
        return 0;
    }

    public void setStateInvalid() {
    }

    public void setCellLocationData(int a0, int a1, int a2) {
    }

    public void setCellLocationData(int a0, int a1, int a2, int a3, int a4) {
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

    public void fillInNotifierBundle(android.os.Bundle a0) {
    }

    public static double convertQuartSecToDecDegrees(int a0) {
        return 0.0;
    }
}
