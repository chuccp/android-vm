package javax.net.ssl;

import java.security.cert.Certificate;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;

/**
 * 宿主 TLS 信任面的 guest 投影。
 *
 * 真实证书链/主机名校验在宿主 TLS 栈（Android 系统信任锚 + HTTPS endpoint
 * identification）完成；acceptedIssuers 投影宿主系统信任根，供 OkHttp 等
 * CertificateChainCleaner / TrustRootIndex 做 guest 侧链整理与 pin 校验。
 */
public final class BridgedX509TrustManager implements X509TrustManager {
    public BridgedX509TrustManager() {
    }

    private static volatile X509Certificate[] sAcceptedIssuers;

    @Override
    public void checkClientTrusted(X509Certificate[] chain, String authType)
            throws CertificateException {
        // 宿主已校验（客户端证书面未桥接；服务端信任不在此重复判定）。
    }

    @Override
    public void checkServerTrusted(X509Certificate[] chain, String authType)
            throws CertificateException {
        // 宿主已校验。
    }

    @Override
    public X509Certificate[] getAcceptedIssuers() {
        X509Certificate[] cached = sAcceptedIssuers;
        if (cached != null) return cached.clone();
        X509Certificate[] loaded = loadAcceptedIssuers();
        sAcceptedIssuers = loaded;
        return loaded.clone();
    }

    private static X509Certificate[] loadAcceptedIssuers() {
        try {
            String metadata = VmTls.trustAnchors();
            Certificate[] parsed = BridgedCertificateCodec.decodeFromMetadata(metadata);
            java.util.List<X509Certificate> certs = new java.util.ArrayList<>();
            for (Certificate c : parsed) {
                if (c instanceof X509Certificate) {
                    X509Certificate x = (X509Certificate) c;
                    certs.add(x);
                    if (x instanceof BridgedX509Certificate) {
                        BridgedX509Certificate bx = (BridgedX509Certificate) x;
                        BridgedX509Certificate.registerIssuerKey(
                                bx.getSubjectDNString(), bx.getPublicKeyEncoded());
                    }
                }
            }
            return certs.toArray(new X509Certificate[0]);
        } catch (Throwable ignored) {
            return new X509Certificate[0];
        }
    }
}
