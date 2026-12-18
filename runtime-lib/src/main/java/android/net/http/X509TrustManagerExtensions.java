package android.net.http;

/**
 * Guest 侧 android.net.http.X509TrustManagerExtensions（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class X509TrustManagerExtensions {

    public X509TrustManagerExtensions() {
    }

    public X509TrustManagerExtensions(javax.net.ssl.X509TrustManager a0) {
    }

    public java.util.List checkServerTrusted(java.security.cert.X509Certificate[] a0, java.lang.String a1, java.lang.String a2) {
        return null;
    }

    public boolean isUserAddedCertificate(java.security.cert.X509Certificate a0) {
        return false;
    }

    public boolean isSameTrustConfiguration(java.lang.String a0, java.lang.String a1) {
        return false;
    }
}
