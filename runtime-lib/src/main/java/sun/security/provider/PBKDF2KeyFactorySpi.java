package sun.security.provider;

import java.nio.charset.StandardCharsets;
import java.security.InvalidKeyException;
import java.security.spec.InvalidKeySpecException;
import java.security.spec.KeySpec;
import javax.crypto.Mac;
import javax.crypto.SecretKey;
import javax.crypto.SecretKeyFactorySpi;
import javax.crypto.spec.PBEKeySpec;
import javax.crypto.spec.SecretKeySpec;

/**
 * PKCS#5 PBKDF2 (RFC 2898 / RFC 8018) SecretKeyFactory，PRF = HmacSHA1。
 * Android 上由 Conscrypt/BouncyCastle 提供 PBKDF2WithHmacSHA1；安全 SDK 用它
 * 从口令派生会话密钥。
 */
public class PBKDF2KeyFactorySpi extends SecretKeyFactorySpi {
    private final String prf;
    private final String algo;

    public PBKDF2KeyFactorySpi() {
        this("HmacSHA1", "PBKDF2WithHmacSHA1");
    }

    protected PBKDF2KeyFactorySpi(String prf, String algo) {
        this.prf = prf;
        this.algo = algo;
    }

    @Override
    protected SecretKey engineGenerateSecret(KeySpec keySpec)
            throws InvalidKeySpecException {
        if (!(keySpec instanceof PBEKeySpec)) {
            throw new InvalidKeySpecException("Invalid key spec: expected PBEKeySpec");
        }
        PBEKeySpec spec = (PBEKeySpec) keySpec;
        char[] pw = spec.getPassword();
        byte[] salt = spec.getSalt();
        int iter = spec.getIterationCount();
        int keyLen = spec.getKeyLength();
        if (iter <= 0 || keyLen <= 0 || salt == null) {
            throw new InvalidKeySpecException("Missing PBEKeySpec parameters");
        }
        byte[] pass = new String(pw == null ? new char[0] : pw)
                .getBytes(StandardCharsets.UTF_8);
        byte[] dk = pbkdf2(pass, salt, iter, (keyLen + 7) / 8);
        return new SecretKeySpec(dk, algo);
    }

    private byte[] pbkdf2(byte[] pass, byte[] salt, int iterations, int dkLen)
            throws InvalidKeySpecException {
        try {
            Mac mac = Mac.getInstance(prf);
            mac.init(new SecretKeySpec(pass, prf));
            int hLen = mac.getMacLength();
            if (hLen <= 0) hLen = 20;
            byte[] out = new byte[dkLen];
            int blocks = (dkLen + hLen - 1) / hLen;
            byte[] saltBlock = new byte[salt.length + 4];
            System.arraycopy(salt, 0, saltBlock, 0, salt.length);
            int pos = 0;
            for (int i = 1; i <= blocks; i++) {
                saltBlock[salt.length] = (byte) (i >>> 24);
                saltBlock[salt.length + 1] = (byte) (i >>> 16);
                saltBlock[salt.length + 2] = (byte) (i >>> 8);
                saltBlock[salt.length + 3] = (byte) i;
                byte[] u = mac.doFinal(saltBlock);
                byte[] t = u.clone();
                for (int j = 1; j < iterations; j++) {
                    u = mac.doFinal(u);
                    for (int k = 0; k < t.length; k++) t[k] ^= u[k];
                }
                int n = Math.min(hLen, dkLen - pos);
                System.arraycopy(t, 0, out, pos, n);
                pos += n;
            }
            return out;
        } catch (Exception e) {
            throw new InvalidKeySpecException("PBKDF2 failure: " + e, e);
        }
    }

    @Override
    protected KeySpec engineGetKeySpec(SecretKey key, Class<?> keySpec)
            throws InvalidKeySpecException {
        if (key == null || key.getEncoded() == null) {
            throw new InvalidKeySpecException("key has no encoding");
        }
        if (PBEKeySpec.class.isAssignableFrom(keySpec)) {
            throw new InvalidKeySpecException("Cannot reconstruct PBEKeySpec from derived key");
        }
        throw new InvalidKeySpecException("Unsupported key spec: " + keySpec);
    }

    @Override
    protected SecretKey engineTranslateKey(SecretKey key) throws InvalidKeyException {
        if (key == null || key.getEncoded() == null) {
            throw new InvalidKeyException("key has no encoding");
        }
        return new SecretKeySpec(key.getEncoded(), algo);
    }

    /** PBKDF2WithHmacSHA256 变体。 */
    public static final class HmacSHA256 extends PBKDF2KeyFactorySpi {
        public HmacSHA256() {
            super("HmacSHA256", "PBKDF2WithHmacSHA256");
        }
    }
}
