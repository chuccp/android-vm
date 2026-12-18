package android.net.wifi.hotspot2;

/**
 * Guest 侧 android.net.wifi.hotspot2.PasspointConfiguration（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class PasspointConfiguration implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public PasspointConfiguration() {
    }

    public PasspointConfiguration(android.net.wifi.hotspot2.PasspointConfiguration a0) {
    }

    public void setHomeSp(android.net.wifi.hotspot2.pps.HomeSp a0) {
    }

    public android.net.wifi.hotspot2.pps.HomeSp getHomeSp() {
        return null;
    }

    public void setCredential(android.net.wifi.hotspot2.pps.Credential a0) {
    }

    public android.net.wifi.hotspot2.pps.Credential getCredential() {
        return null;
    }

    public void setSubscriptionExpirationTimeInMillis(long a0) {
    }

    public long getSubscriptionExpirationTimeMillis() {
        return 0L;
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

    public java.lang.String toString() {
        return null;
    }

    public boolean isOsuProvisioned() {
        return false;
    }

    public java.lang.String getUniqueId() {
        return null;
    }

    public void setDecoratedIdentityPrefix(java.lang.String a0) {
    }

    public java.lang.String getDecoratedIdentityPrefix() {
        return null;
    }
}
