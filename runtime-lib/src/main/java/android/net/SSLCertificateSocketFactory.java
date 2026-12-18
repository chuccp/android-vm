package android.net;

/**
 * Guest 侧 android.net.SSLCertificateSocketFactory（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class SSLCertificateSocketFactory {

    public SSLCertificateSocketFactory() {
    }

    public SSLCertificateSocketFactory(int a0) {
    }

    public static javax.net.SocketFactory getDefault(int a0) {
        return null;
    }

    public static javax.net.ssl.SSLSocketFactory getDefault(int a0, android.net.SSLSessionCache a1) {
        return null;
    }

    public static javax.net.ssl.SSLSocketFactory getInsecure(int a0, android.net.SSLSessionCache a1) {
        return null;
    }

    public void setTrustManagers(javax.net.ssl.TrustManager[] a0) {
    }

    public void setNpnProtocols(byte[][] a0) {
    }

    public byte[] getNpnSelectedProtocol(java.net.Socket a0) {
        return null;
    }

    public void setKeyManagers(javax.net.ssl.KeyManager[] a0) {
    }

    public void setUseSessionTickets(java.net.Socket a0, boolean a1) {
    }

    public void setHostname(java.net.Socket a0, java.lang.String a1) {
    }

    public java.net.Socket createSocket(java.net.Socket a0, java.lang.String a1, int a2, boolean a3) {
        return null;
    }

    public java.net.Socket createSocket() {
        return null;
    }

    public java.net.Socket createSocket(java.net.InetAddress a0, int a1, java.net.InetAddress a2, int a3) {
        return null;
    }

    public java.net.Socket createSocket(java.net.InetAddress a0, int a1) {
        return null;
    }

    public java.net.Socket createSocket(java.lang.String a0, int a1, java.net.InetAddress a2, int a3) {
        return null;
    }

    public java.net.Socket createSocket(java.lang.String a0, int a1) {
        return null;
    }

    public java.lang.String[] getDefaultCipherSuites() {
        return null;
    }

    public java.lang.String[] getSupportedCipherSuites() {
        return null;
    }
}
