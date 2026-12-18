package android.webkit;

/**
 * Guest 侧 android.webkit.ClientCertRequest（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ClientCertRequest {

    public ClientCertRequest() {
    }

    public java.lang.String[] getKeyTypes() {
        return null;
    }

    public java.security.Principal[] getPrincipals() {
        return null;
    }

    public java.lang.String getHost() {
        return null;
    }

    public int getPort() {
        return 0;
    }

    public void proceed(java.security.PrivateKey a0, java.security.cert.X509Certificate[] a1) {
    }

    public void ignore() {
    }

    public void cancel() {
    }
}
