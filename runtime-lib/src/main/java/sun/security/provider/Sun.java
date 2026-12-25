package sun.security.provider;

import java.security.Provider;
import java.util.Arrays;

/**
 * SUN provider（§31.7 C 档 lib：OpenJDK 公开面形态）。
 *
 * <p>服务表按链上所需逐项落（SecureRandom.SHA1PRNG → 本包 SHA1PRNG 实现；
 * SunEntries 常量面 DEF_SECURE_RANDOM_ALGO=DRBG 未注册 → SecureRandom
 * getDefaultPRNG 走 SHA1PRNG 直建回退，OpenJDK 同款语义）。
 */
public final class Sun extends Provider {

    private static final long serialVersionUID = 6440182097789147485L;

    public Sun() {
        super("SUN", "1.0", "SUN (SHA1PRNG SecureRandom)");
        putService(new Service(this, "SecureRandom", "SHA1PRNG",
                "sun.security.provider.SecureRandom", null, null));
        // 摘要面（okio Buffer.sha256 / MessageDigest.getInstance 链）：
        // SHA-256（FIPS 180-4）、SHA-1（FIPS 180-4）、MD5（RFC 1321）
        putService(new Service(this, "MessageDigest", "SHA-256",
                "sun.security.provider.SHA256", Arrays.asList("SHA256"), null));
        // Android 语义：getInstance("SHA") / ("SHA1") 等价于 SHA-1（AndroidOpenSSL
        // 提供商注册了 "SHA" 别名；OpenJDK SUN provider 未注册，导致大量
        // Android 应用在 MessageDigest.getInstance("SHA") 处抛 NoSuchAlgorithmException）。
        putService(new Service(this, "MessageDigest", "SHA-1",
                "sun.security.provider.SHA1", Arrays.asList("SHA", "SHA1"), null));
        putService(new Service(this, "MessageDigest", "MD5",
                "sun.security.provider.MD5", null, null));
        // HMAC 面（知乎 API 签名/云 ID 请求链）：HmacSHA256 / HmacSHA1
        putService(new Service(this, "Mac", "HmacSHA256",
                "sun.security.provider.HmacSHA256", Arrays.asList("HMACSHA256"), null));
        putService(new Service(this, "Mac", "HmacSHA1",
                "sun.security.provider.HmacSHA1", Arrays.asList("HMACSHA1"), null));
        // AES-CBC/ECB + PKCS5Padding + KeyGenerator.AES（纯 Java 实现）
        putService(new Service(this, "Cipher", "AES",
                "sun.security.provider.AesCipherSpi", null, null));
        putService(new Service(this, "KeyGenerator", "AES",
                "sun.security.provider.AesKeyGenerator", null, null));
        // RSA 面（Android javax.crypto.Cipher / KeyFactory 常见语义）：
        // PKCS#1 v1.5 公钥加密/私钥解密（TLog/安全 SDK/证书链）
        putService(new Service(this, "KeyStore", "jks",
                "sun.security.provider.JksKeyStoreSpi", null, null));
        putService(new Service(this, "KeyFactory", "RSA",
                "sun.security.provider.RSAKeyFactorySpi", null, null));
        putService(new Service(this, "Cipher", "RSA",
                "sun.security.provider.RSACipherSpi", null, null));
        // PBKDF2 密钥派生（淘宝安全 SDK 会话密钥派生）
        putService(new Service(this, "SecretKeyFactory", "PBKDF2WithHmacSHA1",
                "sun.security.provider.PBKDF2KeyFactorySpi", null, null));
        putService(new Service(this, "SecretKeyFactory", "PBKDF2WithHmacSHA256",
                "sun.security.provider.PBKDF2KeyFactorySpi$HmacSHA256", null, null));
        // 3DES（DESede/ECB/NoPadding 等）
        putService(new Service(this, "Cipher", "DESede",
                "sun.security.provider.DESedeCipherSpi", Arrays.asList("TripleDES"), null));
        // X.509 证书工厂（CertificateFactory.getInstance("X.509"/"X509")）
        putService(new Service(this, "CertificateFactory", "X.509",
                "sun.security.provider.X509CertificateFactorySpi",
                Arrays.asList("X509"), null));
        // RSA PKCS#1 v1.5 签名（JarVerifier/APK 签名校验通用语义）
        putService(new Service(this, "Signature", "SHA256withRSA",
                "sun.security.provider.RSASignatureSpi$SHA256withRSA",
                Arrays.asList("SHA256withRSAEncryption", "OID.1.2.840.113549.1.1.11",
                        "1.2.840.113549.1.1.11"), null));
        putService(new Service(this, "Signature", "SHA1withRSA",
                "sun.security.provider.RSASignatureSpi$SHA1withRSA",
                Arrays.asList("SHAwithRSA", "SHA1withRSAEncryption",
                        "OID.1.2.840.113549.1.1.5", "1.2.840.113549.1.1.5"), null));
        putService(new Service(this, "Signature", "MD5withRSA",
                "sun.security.provider.RSASignatureSpi$MD5withRSA",
                Arrays.asList("MD5withRSAEncryption", "OID.1.2.840.113549.1.1.4",
                        "1.2.840.113549.1.1.4"), null));
    }
}
