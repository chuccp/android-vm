package android.net.http;

/**
 * Guest 侧 android.net.http.SslError（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class SslError {

    public static final int SSL_DATE_INVALID = 4;
    public static final int SSL_EXPIRED = 1;
    public static final int SSL_IDMISMATCH = 2;
    public static final int SSL_INVALID = 5;
    public static final int SSL_MAX_ERROR = 6;
    public static final int SSL_NOTYETVALID = 0;
    public static final int SSL_UNTRUSTED = 3;

    public SslError() {
    }

    public SslError(int a0, android.net.http.SslCertificate a1) {
    }

    public SslError(int a0, java.security.cert.X509Certificate a1) {
    }

    public SslError(int a0, android.net.http.SslCertificate a1, java.lang.String a2) {
    }

    public SslError(int a0, java.security.cert.X509Certificate a1, java.lang.String a2) {
    }

    public android.net.http.SslCertificate getCertificate() {
        return null;
    }

    public java.lang.String getUrl() {
        return null;
    }

    public boolean addError(int a0) {
        return false;
    }

    public boolean hasError(int a0) {
        return false;
    }

    public int getPrimaryError() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }
}
