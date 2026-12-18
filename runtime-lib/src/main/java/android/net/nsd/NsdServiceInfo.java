package android.net.nsd;

/**
 * Guest 侧 android.net.nsd.NsdServiceInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class NsdServiceInfo implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public NsdServiceInfo() {
    }

    public java.lang.String getServiceName() {
        return null;
    }

    public void setServiceName(java.lang.String a0) {
    }

    public java.lang.String getServiceType() {
        return null;
    }

    public void setServiceType(java.lang.String a0) {
    }

    public java.net.InetAddress getHost() {
        return null;
    }

    public void setHost(java.net.InetAddress a0) {
    }

    public int getPort() {
        return 0;
    }

    public void setPort(int a0) {
    }

    public java.util.List getHostAddresses() {
        return null;
    }

    public void setHostAddresses(java.util.List a0) {
    }

    public void setAttribute(java.lang.String a0, java.lang.String a1) {
    }

    public void removeAttribute(java.lang.String a0) {
    }

    public java.util.Map getAttributes() {
        return null;
    }

    public android.net.Network getNetwork() {
        return null;
    }

    public void setNetwork(android.net.Network a0) {
    }

    public void setSubtypes(java.util.Set a0) {
    }

    public java.util.Set getSubtypes() {
        return null;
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
