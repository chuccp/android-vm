package android.telephony.gsm;

/**
 * Guest 侧 android.telephony.gsm.GsmCellLocation（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class GsmCellLocation extends android.telephony.CellLocation {

    public GsmCellLocation() {
    }

    public GsmCellLocation(android.os.Bundle a0) {
    }

    public int getLac() {
        return 0;
    }

    public int getCid() {
        return 0;
    }

    public int getPsc() {
        return 0;
    }

    public void setStateInvalid() {
    }

    public void setLacAndCid(int a0, int a1) {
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
}
