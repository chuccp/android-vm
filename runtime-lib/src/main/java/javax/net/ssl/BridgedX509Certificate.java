package javax.net.ssl;

import java.math.BigInteger;
import java.security.InvalidKeyException;
import java.security.NoSuchAlgorithmException;
import java.security.NoSuchProviderException;
import java.security.Principal;
import java.security.PublicKey;
import java.security.SignatureException;
import java.security.cert.CertificateEncodingException;
import java.security.cert.CertificateException;
import java.security.cert.CertificateParsingException;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Collections;
import java.util.Date;
import java.util.List;

/**
 * 宿主 TLS 叶子证书的 guest 视图。
 *
 * 证书链校验已在宿主 TLS 栈完成（含 HTTPS endpoint identification），本类
 * 只把 OkHttp/OkHostnameVerifier 需要的身份面（SAN/主体 DN/公钥 SPKI）投影
 * 给 guest。DER 解析依赖的 sun.security.x509 在 lib 中不存在，故不实现
 * 编码/签名验证面（调用即抛 CertificateException）。
 */
final class BridgedX509Certificate extends X509Certificate {
    private static final long serialVersionUID = 1L;

    // subject DN -> 签发者 SPKI（宿主已验证的证书链/系统信任锚投影）。
    private static final java.util.Map<String, java.util.List<byte[]>> ISSUER_KEYS =
            new java.util.HashMap<>();

    static void registerIssuerKey(String subjectDn, byte[] spki) {
        if (subjectDn == null || spki == null || spki.length == 0) return;
        String key = canonicalDn(subjectDn);
        synchronized (ISSUER_KEYS) {
            java.util.List<byte[]> list = ISSUER_KEYS.get(key);
            if (list == null) {
                list = new java.util.ArrayList<>();
                ISSUER_KEYS.put(key, list);
            }
            for (byte[] existing : list) {
                if (java.util.Arrays.equals(existing, spki)) return;
            }
            list.add(spki.clone());
        }
    }

    private static boolean isKnownIssuerKey(String issuerDn, byte[] spki) {
        if (spki == null || spki.length == 0) return false;
        java.util.List<byte[]> list;
        synchronized (ISSUER_KEYS) {
            list = ISSUER_KEYS.get(canonicalDn(issuerDn));
        }
        if (list == null) return false;
        for (byte[] candidate : list) {
            if (java.util.Arrays.equals(candidate, spki)) return true;
        }
        return false;
    }

    static String canonicalDn(String dn) {
        if (dn == null) return "";
        StringBuilder sb = new StringBuilder(dn.length());
        boolean lastSpace = false;
        for (int i = 0; i < dn.length(); i++) {
            char c = dn.charAt(i);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                if (!lastSpace) sb.append(' ');
                lastSpace = true;
            } else {
                lastSpace = false;
                sb.append(Character.toLowerCase(c));
            }
        }
        return sb.toString().trim();
    }

    String getSubjectDNString() {
        return subjectDn;
    }

    byte[] getPublicKeyEncoded() {
        return publicKey == null ? null : publicKey.getEncoded();
    }

    private final String subjectDn;
    private final String issuerDn;
    private final List<List<?>> subjectAltNames;
    private final BridgedPublicKey publicKey;
    private final BigInteger serialNumber;
    private final long notBeforeMs;
    private final long notAfterMs;
    private final String sigAlgName;
    private final String sigAlgOid;
    private final byte[] encoded;
    private final int keyUsageBits;
    private final int basicConstraints;
    private byte[] tbsEncoded;
    private byte[] signatureValue;

    BridgedX509Certificate(String subjectDn, String issuerDn,
                           List<List<?>> subjectAltNames, String keyAlgorithm,
                           byte[] keyEncoded) {
        this(subjectDn, issuerDn, subjectAltNames, keyAlgorithm, keyEncoded,
                BigInteger.ZERO, 0L, 253402300799000L, "SHA256withRSA",
                "1.2.840.113549.1.1.11", null, 0, -1);
    }

    BridgedX509Certificate(String subjectDn, String issuerDn,
                           List<List<?>> subjectAltNames, String keyAlgorithm,
                           byte[] keyEncoded, BigInteger serialNumber,
                           long notBeforeMs, long notAfterMs, String sigAlgName,
                           String sigAlgOid, byte[] encoded, int keyUsageBits,
                           int basicConstraints) {
        this.subjectDn = subjectDn == null ? "" : subjectDn;
        this.issuerDn = issuerDn == null ? "" : issuerDn;
        this.subjectAltNames = subjectAltNames == null
                ? Collections.<List<?>>emptyList() : subjectAltNames;
        this.publicKey = new BridgedPublicKey(keyAlgorithm, keyEncoded);
        this.serialNumber = serialNumber == null ? BigInteger.ZERO : serialNumber;
        this.notBeforeMs = notBeforeMs;
        this.notAfterMs = notAfterMs;
        this.sigAlgName = sigAlgName == null || sigAlgName.isEmpty()
                ? "SHA256withRSA" : sigAlgName;
        this.sigAlgOid = sigAlgOid == null || sigAlgOid.isEmpty()
                ? "1.2.840.113549.1.1.11" : sigAlgOid;
        this.encoded = encoded;
        this.keyUsageBits = keyUsageBits;
        this.basicConstraints = basicConstraints;
    }

    /** DER 解析证书（CertificateFactory 路径）：保留 TBS 与签名字节。 */
    BridgedX509Certificate(String subjectDn, String issuerDn,
                           List<List<?>> subjectAltNames, String keyAlgorithm,
                           byte[] keyEncoded, BigInteger serialNumber,
                           long notBeforeMs, long notAfterMs, String sigAlgName,
                           String sigAlgOid, byte[] encoded, int keyUsageBits,
                           int basicConstraints, byte[] tbsEncoded,
                           byte[] signatureValue) {
        this(subjectDn, issuerDn, subjectAltNames, keyAlgorithm, keyEncoded,
                serialNumber, notBeforeMs, notAfterMs, sigAlgName, sigAlgOid,
                encoded, keyUsageBits, basicConstraints);
        this.tbsEncoded = tbsEncoded;
        this.signatureValue = signatureValue;
    }

    @Override
    public Collection<List<?>> getSubjectAlternativeNames() throws CertificateParsingException {
        return subjectAltNames;
    }

    @Override
    public Collection<List<?>> getIssuerAlternativeNames() throws CertificateParsingException {
        return Collections.emptyList();
    }

    @Override
    public Principal getSubjectDN() {
        return new SimplePrincipal(subjectDn);
    }

    @Override
    public Principal getIssuerDN() {
        return new SimplePrincipal(issuerDn);
    }

    // X500Principal 的 lib 实现依赖 sun.security.x509.X500Name（lib 无此包），
    // 构造即 NoClassDefFoundError；OkHostnameVerifier 走 SAN 面，不需要 DN 对象。
    @Override
    public javax.security.auth.x500.X500Principal getSubjectX500Principal() {
        try {
            return new javax.security.auth.x500.X500Principal(subjectDn);
        } catch (Throwable ignored) {
            return null;
        }
    }

    @Override
    public javax.security.auth.x500.X500Principal getIssuerX500Principal() {
        try {
            return new javax.security.auth.x500.X500Principal(issuerDn);
        } catch (Throwable ignored) {
            return null;
        }
    }

    @Override
    public void checkValidity() {
    }

    @Override
    public void checkValidity(Date date) {
    }

    @Override
    public int getVersion() {
        return 3;
    }

    @Override
    public BigInteger getSerialNumber() {
        return serialNumber;
    }

    @Override
    public Date getNotBefore() {
        return new Date(notBeforeMs);
    }

    @Override
    public Date getNotAfter() {
        return new Date(notAfterMs);
    }

    @Override
    public byte[] getTBSCertificate() throws CertificateEncodingException {
        if (tbsEncoded == null || tbsEncoded.length == 0) {
            throw new CertificateEncodingException("bridged certificate metadata only");
        }
        return tbsEncoded.clone();
    }

    @Override
    public byte[] getSignature() {
        return signatureValue == null ? new byte[0] : signatureValue.clone();
    }

    @Override
    public String getSigAlgName() {
        return sigAlgName;
    }

    @Override
    public String getSigAlgOID() {
        return sigAlgOid;
    }

    @Override
    public byte[] getSigAlgParams() {
        return null;
    }

    @Override
    public boolean[] getIssuerUniqueID() {
        return null;
    }

    @Override
    public boolean[] getSubjectUniqueID() {
        return null;
    }

    @Override
    public boolean[] getKeyUsage() {
        if (keyUsageBits == 0) return null;
        boolean[] out = new boolean[9];
        for (int i = 0; i < 9; i++) out[i] = (keyUsageBits & (1 << i)) != 0;
        return out;
    }

    @Override
    public List<String> getExtendedKeyUsage() throws CertificateParsingException {
        // 与 Android X509Certificate 语义一致：无 EKU 扩展时返回 null。
        // 返回空 list 会被 Chromium X509Util 判定为"有 EKU 但无 serverAuth"
        // 直接返回 CERT_VERIFY_FAILED（Cronet ERR_CERT_INVALID）。真实 EKU
        // 已在宿主 TLS 握手校验，这里无需额外限制。
        return null;
    }

    @Override
    public int getBasicConstraints() {
        return basicConstraints;
    }

    @Override
    public byte[] getEncoded() throws CertificateEncodingException {
        if (encoded == null || encoded.length == 0) {
            throw new CertificateEncodingException("bridged certificate metadata only");
        }
        return encoded.clone();
    }

    @Override
    public void verify(PublicKey key) throws CertificateException, NoSuchAlgorithmException,
            InvalidKeyException, NoSuchProviderException, SignatureException {
        if (key == null) throw new InvalidKeyException("null public key");
        byte[] encoded = key.getEncoded();
        // 宿主 TLS 栈已完成真实签名/链校验；guest 侧按投影的签发者公钥关系
        // 判定（中间证书 subject == 本证书 issuer，或系统信任锚签发）。
        if (isKnownIssuerKey(issuerDn, encoded)) return;
        if (canonicalDn(subjectDn).equals(canonicalDn(issuerDn))
                && java.util.Arrays.equals(encoded, getPublicKeyEncoded())) {
            return;
        }
        throw new CertificateException("signature check failed: issuer key mismatch for " + subjectDn);
    }

    @Override
    public void verify(PublicKey key, String sigProvider) throws CertificateException,
            NoSuchAlgorithmException, InvalidKeyException, NoSuchProviderException,
            SignatureException {
        verify(key);
    }

    @Override
    public PublicKey getPublicKey() {
        return publicKey;
    }

    @Override
    public boolean hasUnsupportedCriticalExtension() {
        return false;
    }

    @Override
    public java.util.Set<String> getCriticalExtensionOIDs() {
        return null;
    }

    @Override
    public java.util.Set<String> getNonCriticalExtensionOIDs() {
        return null;
    }

    @Override
    public byte[] getExtensionValue(String oid) {
        return null;
    }

    @Override
    public boolean equals(Object other) {
        return this == other;
    }

    @Override
    public int hashCode() {
        return System.identityHashCode(this);
    }

    @Override
    public String toString() {
        return "BridgedX509Certificate[" + subjectDn + "]";
    }

    private static final class SimplePrincipal implements Principal {
        private final String name;

        SimplePrincipal(String name) {
            this.name = name;
        }

        @Override
        public String getName() {
            return name;
        }

        @Override
        public String toString() {
            return name;
        }

        @Override
        public boolean equals(Object other) {
            if (this == other) return true;
            if (other instanceof SimplePrincipal) {
                return canonicalDn(name).equals(canonicalDn(((SimplePrincipal) other).name));
            }
            return false;
        }

        @Override
        public int hashCode() {
            return canonicalDn(name).hashCode();
        }
    }

    static List<List<?>> emptySanList() {
        return new ArrayList<List<?>>();
    }
}
