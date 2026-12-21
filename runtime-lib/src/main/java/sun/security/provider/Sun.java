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
        putService(new Service(this, "KeyFactory", "RSA",
                "sun.security.provider.RSAKeyFactorySpi", null, null));
        putService(new Service(this, "Cipher", "RSA",
                "sun.security.provider.RSACipherSpi", null, null));
    }
}
