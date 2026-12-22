package sun.security.provider;

import java.math.BigInteger;
import java.security.InvalidKeyException;
import java.security.InvalidParameterException;
import java.security.MessageDigest;
import java.security.PrivateKey;
import java.security.PublicKey;
import java.security.SignatureException;
import java.security.SignatureSpi;
import java.security.interfaces.RSAPrivateCrtKey;
import java.security.interfaces.RSAPrivateKey;
import java.security.interfaces.RSAPublicKey;

/**
 * RSA PKCS#1 v1.5 签名/验签（SHA256withRSA / SHA1withRSA / MD5withRSA）。
 *
 * <p>用于 JarVerifier/APK 签名校验、SDK 证书校验等通用 Android 安全语义；
 * 纯 Java BigInteger 模幂实现，不依赖宿主密钥材料。
 */
public abstract class RSASignatureSpi extends SignatureSpi {
    private final String digestAlg;
    private final byte[] digestPrefix;
    private MessageDigest digest;
    private boolean verifying;
    private BigInteger modulus;
    private BigInteger publicExponent;
    private BigInteger privateExponent;
    private BigInteger primeP;
    private BigInteger primeQ;
    private BigInteger primeExponentP;
    private BigInteger primeExponentQ;
    private BigInteger crtCoefficient;
    private int keyBytes;
    private boolean initialized;

    protected RSASignatureSpi(String digestAlg, String digestPrefixHex) {
        this.digestAlg = digestAlg;
        this.digestPrefix = hex(digestPrefixHex);
    }

    private static byte[] hex(String s) {
        byte[] out = new byte[s.length() / 2];
        for (int i = 0; i < out.length; i++) {
            out[i] = (byte) Integer.parseInt(s.substring(i * 2, i * 2 + 2), 16);
        }
        return out;
    }

    private static byte[] toFixedLength(BigInteger value, int length) {
        byte[] raw = value.toByteArray();
        byte[] out = new byte[length];
        if (raw.length == length) return raw;
        if (raw.length == length + 1 && raw[0] == 0) {
            System.arraycopy(raw, 1, out, 0, length);
            return out;
        }
        if (raw.length > length) {
            System.arraycopy(raw, raw.length - length, out, 0, length);
            return out;
        }
        System.arraycopy(raw, 0, out, length - raw.length, raw.length);
        return out;
    }

    private void resetDigest() {
        digest = newDigest();
    }

    private MessageDigest newDigest() {
        try {
            return MessageDigest.getInstance(digestAlg);
        } catch (Exception e) {
            throw new IllegalStateException("digest unavailable: " + digestAlg, e);
        }
    }

    private void clearKey() {
        modulus = null;
        publicExponent = null;
        privateExponent = null;
        primeP = null;
        primeQ = null;
        primeExponentP = null;
        primeExponentQ = null;
        crtCoefficient = null;
        keyBytes = 0;
        initialized = false;
    }

    @Override
    protected void engineInitVerify(PublicKey publicKey) throws InvalidKeyException {
        if (!(publicKey instanceof RSAPublicKey)) {
            throw new InvalidKeyException("RSA public key required");
        }
        clearKey();
        RSAPublicKey key = (RSAPublicKey) publicKey;
        modulus = key.getModulus();
        publicExponent = key.getPublicExponent();
        if (modulus == null || publicExponent == null || modulus.signum() <= 0) {
            throw new InvalidKeyException("Invalid RSA public key");
        }
        keyBytes = (modulus.bitLength() + 7) / 8;
        verifying = true;
        initialized = true;
        resetDigest();
    }

    @Override
    protected void engineInitSign(PrivateKey privateKey) throws InvalidKeyException {
        if (!(privateKey instanceof RSAPrivateKey)) {
            throw new InvalidKeyException("RSA private key required");
        }
        clearKey();
        RSAPrivateKey key = (RSAPrivateKey) privateKey;
        modulus = key.getModulus();
        privateExponent = key.getPrivateExponent();
        if (modulus == null || privateExponent == null || modulus.signum() <= 0) {
            throw new InvalidKeyException("Invalid RSA private key");
        }
        if (key instanceof RSAPrivateCrtKey) {
            RSAPrivateCrtKey crt = (RSAPrivateCrtKey) key;
            primeP = crt.getPrimeP();
            primeQ = crt.getPrimeQ();
            primeExponentP = crt.getPrimeExponentP();
            primeExponentQ = crt.getPrimeExponentQ();
            crtCoefficient = crt.getCrtCoefficient();
        }
        keyBytes = (modulus.bitLength() + 7) / 8;
        verifying = false;
        initialized = true;
        resetDigest();
    }

    @Override
    protected void engineUpdate(byte b) throws SignatureException {
        if (!initialized) throw new SignatureException("not initialized");
        digest.update(b);
    }

    @Override
    protected void engineUpdate(byte[] b, int off, int len) throws SignatureException {
        if (!initialized) throw new SignatureException("not initialized");
        digest.update(b, off, len);
    }

    private byte[] encodedMessage(byte[] hash) {
        byte[] t = new byte[digestPrefix.length + hash.length];
        System.arraycopy(digestPrefix, 0, t, 0, digestPrefix.length);
        System.arraycopy(hash, 0, t, digestPrefix.length, hash.length);
        if (keyBytes < t.length + 11) {
            throw new IllegalStateException("RSA key too short for digest");
        }
        byte[] em = new byte[keyBytes];
        em[0] = 0x00;
        em[1] = 0x01;
        int padEnd = keyBytes - t.length - 1;
        for (int i = 2; i < padEnd; i++) em[i] = (byte) 0xff;
        em[padEnd] = 0x00;
        System.arraycopy(t, 0, em, padEnd + 1, t.length);
        return em;
    }

    private BigInteger privateOp(BigInteger input) {
        if (primeP != null && primeQ != null && primeExponentP != null
                && primeExponentQ != null && crtCoefficient != null) {
            BigInteger m1 = input.modPow(primeExponentP, primeP);
            BigInteger m2 = input.modPow(primeExponentQ, primeQ);
            BigInteger h = crtCoefficient.multiply(m1.subtract(m2)).mod(primeP);
            return m2.add(h.multiply(primeQ)).mod(modulus);
        }
        return input.modPow(privateExponent, modulus);
    }

    @Override
    protected byte[] engineSign() throws SignatureException {
        if (!initialized || verifying) throw new SignatureException("not initialized for signing");
        byte[] hash = digest.digest();
        resetDigest();
        byte[] em = encodedMessage(hash);
        BigInteger m = new BigInteger(1, em);
        return toFixedLength(privateOp(m), keyBytes);
    }

    @Override
    protected boolean engineVerify(byte[] sigBytes) throws SignatureException {
        if (!initialized || !verifying) throw new SignatureException("not initialized for verification");
        byte[] hash = digest.digest();
        resetDigest();
        if (sigBytes == null || sigBytes.length != keyBytes) return false;
        BigInteger s = new BigInteger(1, sigBytes);
        if (s.compareTo(modulus) >= 0) return false;
        byte[] em = toFixedLength(s.modPow(publicExponent, modulus), keyBytes);
        byte[] expected = encodedMessage(hash);
        if (em.length != expected.length) return false;
        int diff = 0;
        for (int i = 0; i < em.length; i++) diff |= (em[i] ^ expected[i]);
        return diff == 0;
    }

    @Override
    @Deprecated
    protected void engineSetParameter(String param, Object value)
            throws InvalidParameterException {
        throw new InvalidParameterException("Unsupported parameter: " + param);
    }

    @Override
    @Deprecated
    protected Object engineGetParameter(String param) throws InvalidParameterException {
        throw new InvalidParameterException("Unsupported parameter: " + param);
    }

    public static final class SHA256withRSA extends RSASignatureSpi {
        public SHA256withRSA() {
            super("SHA-256", "3031300d060960864801650304020105000420");
        }
    }

    public static final class SHA1withRSA extends RSASignatureSpi {
        public SHA1withRSA() {
            super("SHA-1", "3021300906052b0e03021a05000414");
        }
    }

    public static final class MD5withRSA extends RSASignatureSpi {
        public MD5withRSA() {
            super("MD5", "3020300c06082a864886f70d020505000410");
        }
    }
}
