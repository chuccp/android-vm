package android.net.http;

/**
 * Guest 侧 android.net.http.SslCertificate（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class SslCertificate {

    public SslCertificate() {
    }

    public SslCertificate(java.lang.String a0, java.lang.String a1, java.lang.String a2, java.lang.String a3) {
    }

    public SslCertificate(java.lang.String a0, java.lang.String a1, java.util.Date a2, java.util.Date a3) {
    }

    public SslCertificate(java.security.cert.X509Certificate a0) {
    }

    public static android.os.Bundle saveState(android.net.http.SslCertificate a0) {
        return null;
    }

    public static android.net.http.SslCertificate restoreState(android.os.Bundle a0) {
        return null;
    }

    public java.util.Date getValidNotBeforeDate() {
        return null;
    }

    public java.lang.String getValidNotBefore() {
        return null;
    }

    public java.util.Date getValidNotAfterDate() {
        return null;
    }

    public java.lang.String getValidNotAfter() {
        return null;
    }

    public android.net.http.SslCertificate.DName getIssuedTo() {
        return null;
    }

    public android.net.http.SslCertificate.DName getIssuedBy() {
        return null;
    }

    public java.security.cert.X509Certificate getX509Certificate() {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }

    public class DName {

        public DName() {
        }

        public DName(android.net.http.SslCertificate a0, java.lang.String a1) {
        }

        public java.lang.String getDName() {
            return null;
        }

        public java.lang.String getCName() {
            return null;
        }

        public java.lang.String getOName() {
            return null;
        }

        public java.lang.String getUName() {
            return null;
        }
    }
}
