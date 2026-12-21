package sun.security.provider;

import java.io.ByteArrayOutputStream;
import java.math.BigInteger;
import java.security.InvalidKeyException;
import java.security.Key;
import java.security.KeyFactorySpi;
import java.security.PrivateKey;
import java.security.PublicKey;
import java.security.interfaces.RSAPrivateCrtKey;
import java.security.interfaces.RSAPrivateKey;
import java.security.interfaces.RSAPublicKey;
import java.security.spec.InvalidKeySpecException;
import java.security.spec.KeySpec;
import java.security.spec.PKCS8EncodedKeySpec;
import java.security.spec.RSAPrivateCrtKeySpec;
import java.security.spec.RSAPrivateKeySpec;
import java.security.spec.RSAPublicKeySpec;
import java.security.spec.X509EncodedKeySpec;

/**
 * 纯 Java RSA KeyFactory（AOSP Conscrypt/BoringSSL 提供同算法的可观察语义）。
 *
 * <p>Android 上 {@code KeyFactory.getInstance("RSA")} 处理 X.509
 * SubjectPublicKeyInfo / PKCS#8 PrivateKeyInfo；这里补齐基础 DER 解析与
 * 编解码，供 javax.crypto.Cipher("RSA/...") 与证书/日志/安全 SDK 使用。
 */
public final class RSAKeyFactorySpi extends KeyFactorySpi {

    static final class RSAPublicKeyImpl implements RSAPublicKey {
        private static final long serialVersionUID = 1L;
        private final BigInteger modulus;
        private final BigInteger exponent;
        private byte[] encoded;

        RSAPublicKeyImpl(BigInteger modulus, BigInteger exponent) {
            this.modulus = modulus;
            this.exponent = exponent;
        }

        @Override public BigInteger getModulus() { return modulus; }
        @Override public BigInteger getPublicExponent() { return exponent; }
        @Override public String getAlgorithm() { return "RSA"; }
        @Override public String getFormat() { return "X.509"; }

        @Override public byte[] getEncoded() {
            if (encoded == null) {
                encoded = encodeSubjectPublicKeyInfo(modulus, exponent);
            }
            byte[] copy = new byte[encoded.length];
            System.arraycopy(encoded, 0, copy, 0, encoded.length);
            return copy;
        }
    }

    static final class RSAPrivateKeyImpl implements RSAPrivateCrtKey {
        private static final long serialVersionUID = 1L;
        private final BigInteger modulus;
        private final BigInteger publicExponent;
        private final BigInteger privateExponent;
        private final BigInteger primeP;
        private final BigInteger primeQ;
        private final BigInteger primeExponentP;
        private final BigInteger primeExponentQ;
        private final BigInteger crtCoefficient;
        private byte[] encoded;

        RSAPrivateKeyImpl(BigInteger modulus, BigInteger publicExponent,
                          BigInteger privateExponent, BigInteger p, BigInteger q,
                          BigInteger dp, BigInteger dq, BigInteger qi) {
            this.modulus = modulus;
            this.publicExponent = publicExponent;
            this.privateExponent = privateExponent;
            this.primeP = p;
            this.primeQ = q;
            this.primeExponentP = dp;
            this.primeExponentQ = dq;
            this.crtCoefficient = qi;
        }

        @Override public BigInteger getModulus() { return modulus; }
        @Override public BigInteger getPublicExponent() { return publicExponent; }
        @Override public BigInteger getPrivateExponent() { return privateExponent; }
        @Override public BigInteger getPrimeP() { return primeP; }
        @Override public BigInteger getPrimeQ() { return primeQ; }
        @Override public BigInteger getPrimeExponentP() { return primeExponentP; }
        @Override public BigInteger getPrimeExponentQ() { return primeExponentQ; }
        @Override public BigInteger getCrtCoefficient() { return crtCoefficient; }
        @Override public String getAlgorithm() { return "RSA"; }
        @Override public String getFormat() { return "PKCS#8"; }

        @Override public byte[] getEncoded() {
            if (encoded == null) {
                encoded = encodePrivateKeyInfo(this);
            }
            byte[] copy = new byte[encoded.length];
            System.arraycopy(encoded, 0, copy, 0, encoded.length);
            return copy;
        }
    }

    @Override
    protected PublicKey engineGeneratePublic(KeySpec keySpec)
            throws InvalidKeySpecException {
        if (keySpec instanceof X509EncodedKeySpec) {
            byte[] data = ((X509EncodedKeySpec) keySpec).getEncoded();
            try {
                DerReader outer = new DerReader(data);
                DerReader seq = outer.readSequence();
                seq.skipElement();  // AlgorithmIdentifier
                byte[] bitString = seq.readBitString();
                DerReader rsa = new DerReader(bitString);
                DerReader key = rsa.readSequence();
                BigInteger n = key.readPositiveInteger();
                BigInteger e = key.readPositiveInteger();
                return new RSAPublicKeyImpl(n, e);
            } catch (RuntimeException ex) {
                throw new InvalidKeySpecException("Invalid X.509 RSA key: " + ex);
            }
        }
        if (keySpec instanceof RSAPublicKeySpec) {
            RSAPublicKeySpec spec = (RSAPublicKeySpec) keySpec;
            return new RSAPublicKeyImpl(spec.getModulus(), spec.getPublicExponent());
        }
        throw new InvalidKeySpecException("Unsupported key spec: " + keySpec);
    }

    @Override
    protected PrivateKey engineGeneratePrivate(KeySpec keySpec)
            throws InvalidKeySpecException {
        if (keySpec instanceof PKCS8EncodedKeySpec) {
            byte[] data = ((PKCS8EncodedKeySpec) keySpec).getEncoded();
            try {
                DerReader outer = new DerReader(data);
                DerReader seq = outer.readSequence();
                seq.readPositiveInteger();  // version
                seq.skipElement();           // AlgorithmIdentifier
                byte[] inner = seq.readOctetString();
                DerReader key = new DerReader(inner).readSequence();
                key.readPositiveInteger();   // version
                BigInteger n = key.readPositiveInteger();
                BigInteger e = key.readPositiveInteger();
                BigInteger d = key.readPositiveInteger();
                BigInteger p = key.readPositiveInteger();
                BigInteger q = key.readPositiveInteger();
                BigInteger dp = key.readPositiveInteger();
                BigInteger dq = key.readPositiveInteger();
                BigInteger qi = key.readPositiveInteger();
                return new RSAPrivateKeyImpl(n, e, d, p, q, dp, dq, qi);
            } catch (RuntimeException ex) {
                throw new InvalidKeySpecException("Invalid PKCS#8 RSA key: " + ex);
            }
        }
        if (keySpec instanceof RSAPrivateCrtKeySpec) {
            RSAPrivateCrtKeySpec spec = (RSAPrivateCrtKeySpec) keySpec;
            return new RSAPrivateKeyImpl(spec.getModulus(), spec.getPublicExponent(),
                    spec.getPrivateExponent(), spec.getPrimeP(), spec.getPrimeQ(),
                    spec.getPrimeExponentP(), spec.getPrimeExponentQ(),
                    spec.getCrtCoefficient());
        }
        if (keySpec instanceof RSAPrivateKeySpec) {
            RSAPrivateKeySpec spec = (RSAPrivateKeySpec) keySpec;
            return new RSAPrivateKeyImpl(spec.getModulus(), BigInteger.ZERO,
                    spec.getPrivateExponent(), null, null, null, null, null);
        }
        throw new InvalidKeySpecException("Unsupported key spec: " + keySpec);
    }

    @Override
    @SuppressWarnings("unchecked")
    protected <T extends KeySpec> T engineGetKeySpec(Key key, Class<T> keySpec)
            throws InvalidKeySpecException {
        if (key == null || keySpec == null) {
            throw new InvalidKeySpecException("null key or spec");
        }
        try {
            if (key instanceof RSAPublicKey) {
                RSAPublicKey pub = (RSAPublicKey) key;
                if (keySpec == RSAPublicKeySpec.class) {
                    return (T) new RSAPublicKeySpec(pub.getModulus(), pub.getPublicExponent());
                }
                if (keySpec == X509EncodedKeySpec.class) {
                    return (T) new X509EncodedKeySpec(key.getEncoded());
                }
            }
            if (key instanceof RSAPrivateCrtKey) {
                RSAPrivateCrtKey pri = (RSAPrivateCrtKey) key;
                if (keySpec == RSAPrivateCrtKeySpec.class) {
                    return (T) new RSAPrivateCrtKeySpec(pri.getModulus(),
                            pri.getPublicExponent(), pri.getPrivateExponent(),
                            pri.getPrimeP(), pri.getPrimeQ(), pri.getPrimeExponentP(),
                            pri.getPrimeExponentQ(), pri.getCrtCoefficient());
                }
            }
            if (key instanceof RSAPrivateKey) {
                RSAPrivateKey pri = (RSAPrivateKey) key;
                if (keySpec == RSAPrivateKeySpec.class) {
                    return (T) new RSAPrivateKeySpec(pri.getModulus(),
                            pri.getPrivateExponent());
                }
            }
            if (keySpec == PKCS8EncodedKeySpec.class && key instanceof PrivateKey &&
                key.getEncoded() != null) {
                return (T) new PKCS8EncodedKeySpec(key.getEncoded());
            }
            if (keySpec == X509EncodedKeySpec.class && key instanceof PublicKey &&
                key.getEncoded() != null) {
                return (T) new X509EncodedKeySpec(key.getEncoded());
            }
        } catch (RuntimeException ex) {
            throw new InvalidKeySpecException(ex.toString());
        }
        throw new InvalidKeySpecException("Unsupported key/spec combination");
    }

    @Override
    protected Key engineTranslateKey(Key key) throws InvalidKeyException {
        if (key instanceof RSAPublicKey || key instanceof RSAPrivateKey) {
            return key;
        }
        throw new InvalidKeyException("Not an RSA key: " + key);
    }

    // ---- DER helpers ----

    private static final byte[] RSA_ALG_ID = {
        0x30, 0x0d, 0x06, 0x09, 0x2a, (byte) 0x86, 0x48, (byte) 0x86,
        (byte) 0xf7, 0x0d, 0x01, 0x01, 0x01, 0x05, 0x00
    };

    private static byte[] encodeInteger(BigInteger value) {
        byte[] raw = value.toByteArray();
        return tlv(0x02, raw);
    }

    private static byte[] tlv(int tag, byte[] body) {
        ByteArrayOutputStream out = new ByteArrayOutputStream(body.length + 6);
        out.write(tag);
        int len = body.length;
        if (len < 0x80) {
            out.write(len);
        } else if (len <= 0xff) {
            out.write(0x81);
            out.write(len);
        } else if (len <= 0xffff) {
            out.write(0x82);
            out.write((len >> 8) & 0xff);
            out.write(len & 0xff);
        } else {
            out.write(0x83);
            out.write((len >> 16) & 0xff);
            out.write((len >> 8) & 0xff);
            out.write(len & 0xff);
        }
        out.write(body, 0, body.length);
        return out.toByteArray();
    }

    private static byte[] concat(byte[]... parts) {
        int total = 0;
        for (byte[] p : parts) total += p.length;
        byte[] out = new byte[total];
        int pos = 0;
        for (byte[] p : parts) {
            System.arraycopy(p, 0, out, pos, p.length);
            pos += p.length;
        }
        return out;
    }

    private static byte[] encodeSubjectPublicKeyInfo(BigInteger n, BigInteger e) {
        byte[] rsaKey = tlv(0x30, concat(encodeInteger(n), encodeInteger(e)));
        byte[] bitString = tlv(0x03, concat(new byte[] { 0 }, rsaKey));
        return tlv(0x30, concat(RSA_ALG_ID, bitString));
    }

    private static byte[] encodePrivateKeyInfo(RSAPrivateKeyImpl key) {
        byte[] inner = tlv(0x30, concat(
                encodeInteger(BigInteger.ZERO),
                encodeInteger(key.getModulus()),
                encodeInteger(key.getPublicExponent()),
                encodeInteger(key.getPrivateExponent()),
                encodeInteger(key.getPrimeP()),
                encodeInteger(key.getPrimeQ()),
                encodeInteger(key.getPrimeExponentP()),
                encodeInteger(key.getPrimeExponentQ()),
                encodeInteger(key.getCrtCoefficient())));
        byte[] octet = tlv(0x04, inner);
        return tlv(0x30, concat(encodeInteger(BigInteger.ZERO), RSA_ALG_ID, octet));
    }

    private static final class DerReader {
        private final byte[] data;
        private int pos;

        DerReader(byte[] data) {
            this.data = data;
        }

        private int readLength() {
            int first = data[pos++] & 0xff;
            if (first < 0x80) return first;
            int count = first & 0x7f;
            if (count <= 0 || count > 3) throw new IllegalArgumentException("bad length");
            int len = 0;
            for (int i = 0; i < count; i++) {
                len = (len << 8) | (data[pos++] & 0xff);
            }
            return len;
        }

        private int peekTag() {
            return data[pos] & 0xff;
        }

        private int readTag() {
            return data[pos++] & 0xff;
        }

        private byte[] readElementBody(int expectedTag) {
            int tag = readTag();
            if (tag != expectedTag) {
                throw new IllegalArgumentException("tag " + Integer.toHexString(tag)
                        + " != " + Integer.toHexString(expectedTag));
            }
            int len = readLength();
            if (len < 0 || pos + len > data.length) {
                throw new IllegalArgumentException("truncated element");
            }
            byte[] body = new byte[len];
            System.arraycopy(data, pos, body, 0, len);
            pos += len;
            return body;
        }

        DerReader readSequence() {
            return new DerReader(readElementBody(0x30));
        }

        BigInteger readPositiveInteger() {
            byte[] body = readElementBody(0x02);
            if (body.length == 0) throw new IllegalArgumentException("empty integer");
            return new BigInteger(body);
        }

        byte[] readOctetString() {
            return readElementBody(0x04);
        }

        byte[] readBitString() {
            byte[] body = readElementBody(0x03);
            if (body.length == 0) throw new IllegalArgumentException("empty bit string");
            int unused = body[0] & 0xff;
            if (unused != 0) throw new IllegalArgumentException("unsupported unused bits");
            byte[] out = new byte[body.length - 1];
            System.arraycopy(body, 1, out, 0, out.length);
            return out;
        }

        void skipElement() {
            readTag();
            int len = readLength();
            if (len < 0 || pos + len > data.length) {
                throw new IllegalArgumentException("truncated skip");
            }
            pos += len;
        }
    }
}