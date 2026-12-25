package sun.security.provider;

import java.io.ByteArrayOutputStream;
import java.math.BigInteger;
import java.security.AlgorithmParameters;
import java.security.InvalidAlgorithmParameterException;
import java.security.InvalidKeyException;
import java.security.Key;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.security.SecureRandom;
import java.security.interfaces.RSAPrivateCrtKey;
import java.security.interfaces.RSAPrivateKey;
import java.security.interfaces.RSAPublicKey;
import java.security.spec.AlgorithmParameterSpec;
import java.security.spec.MGF1ParameterSpec;

import javax.crypto.BadPaddingException;
import javax.crypto.CipherSpi;
import javax.crypto.IllegalBlockSizeException;
import javax.crypto.NoSuchPaddingException;
import javax.crypto.ShortBufferException;
import javax.crypto.spec.OAEPParameterSpec;
import javax.crypto.spec.PSource;

/**
 * 纯 Java RSA Cipher（ECB + PKCS#1 v1.5 type 2 / NoPadding）。
 * 对齐 Android Conscrypt 的 {@code RSA/ECB/PKCS1Padding} 可观察行为：
 * 公钥加密、私钥解密，密文长度恒为模数字节数 k。
 */
public final class RSACipherSpi extends CipherSpi {

    private int opmode = 0;
    private String mode = "ECB";
    private String padding = "PKCS1Padding";
    private String oaepDigest = "SHA-1";
    private String oaepMgfDigest = "SHA-1";
    private byte[] oaepLabel = new byte[0];
    private BigInteger modulus;
    private BigInteger publicExponent;
    private BigInteger privateExponent;
    private BigInteger primeP;
    private BigInteger primeQ;
    private BigInteger primeExponentP;
    private BigInteger primeExponentQ;
    private BigInteger crtCoefficient;
    private int keyBytes;
    private SecureRandom random;
    private final ByteArrayOutputStream buffered = new ByteArrayOutputStream();

    private static byte[] toFixedLength(BigInteger value, int length) {
        byte[] raw = value.toByteArray();
        byte[] out = new byte[length];
        if (raw.length == length) {
            return raw;
        }
        if (raw.length == length + 1 && raw[0] == 0) {
            System.arraycopy(raw, 1, out, 0, length);
            return out;
        }
        if (raw.length > length) {
            int start = raw.length - length;
            System.arraycopy(raw, start, out, 0, length);
            return out;
        }
        System.arraycopy(raw, 0, out, length - raw.length, raw.length);
        return out;
    }

    private static int positiveBitLength(BigInteger value) {
        return value.bitLength();
    }

    private BigInteger privateOp(BigInteger input) {
        if (primeP != null && primeQ != null && primeExponentP != null
                && primeExponentQ != null && crtCoefficient != null) {
            BigInteger m1 = input.modPow(primeExponentP, primeP);
            BigInteger m2 = input.modPow(primeExponentQ, primeQ);
            BigInteger h = crtCoefficient.multiply(m1.subtract(m2)).mod(primeP);
            return m2.add(h.multiply(primeQ));
        }
        return input.modPow(privateExponent, modulus);
    }

    @Override
    protected void engineSetMode(String mode) throws NoSuchAlgorithmException {
        // Android/BouncyCastle 与 Conscrypt 接受 "RSA/None/*"（等价 ECB）。
        if (mode == null || !(mode.equalsIgnoreCase("ECB")
                || mode.equalsIgnoreCase("None"))) {
            throw new NoSuchAlgorithmException("Unsupported RSA mode: " + mode);
        }
        this.mode = "ECB";
    }

    @Override
    protected void engineSetPadding(String padding) throws NoSuchPaddingException {
        if (padding == null) {
            throw new NoSuchPaddingException("null padding");
        }
        if (padding.equalsIgnoreCase("PKCS1Padding")
                || padding.equalsIgnoreCase("PKCS1")) {
            this.padding = "PKCS1Padding";
        } else if (padding.equalsIgnoreCase("NoPadding")) {
            this.padding = "NoPadding";
        } else if (padding.equalsIgnoreCase("OAEPWithSHA1AndMGF1Padding")
                || padding.equalsIgnoreCase("OAEPWithSHA-1AndMGF1Padding")) {
            this.padding = "OAEP";
            this.oaepDigest = "SHA-1";
            this.oaepMgfDigest = "SHA-1";
            this.oaepLabel = new byte[0];
        } else if (padding.equalsIgnoreCase("OAEPWithSHA256AndMGF1Padding")
                || padding.equalsIgnoreCase("OAEPWithSHA-256AndMGF1Padding")) {
            this.padding = "OAEP";
            this.oaepDigest = "SHA-256";
            this.oaepMgfDigest = "SHA-256";
            this.oaepLabel = new byte[0];
        } else if (padding.equalsIgnoreCase("OAEPPadding")) {
            this.padding = "OAEP";
            this.oaepDigest = "SHA-1";
            this.oaepMgfDigest = "SHA-1";
            this.oaepLabel = new byte[0];
        } else {
            throw new NoSuchPaddingException("Unsupported RSA padding: " + padding);
        }
    }

    @Override
    protected int engineGetBlockSize() {
        return 0;
    }

    @Override
    protected int engineGetOutputSize(int inputLen) {
        return keyBytes > 0 ? keyBytes : Math.max(inputLen, 0);
    }

    @Override
    protected byte[] engineGetIV() {
        return null;
    }

    @Override
    protected AlgorithmParameters engineGetParameters() {
        return null;
    }

    @Override
    protected void engineInit(int opmode, Key key, SecureRandom random)
            throws InvalidKeyException {
        init(opmode, key, random);
    }

    @Override
    protected void engineInit(int opmode, Key key, AlgorithmParameterSpec params,
                              SecureRandom random)
            throws InvalidKeyException, InvalidAlgorithmParameterException {
        if (params != null) {
            if (!"OAEP".equals(padding) || !(params instanceof OAEPParameterSpec)) {
                throw new InvalidAlgorithmParameterException("RSA cipher takes no parameters");
            }
            OAEPParameterSpec spec = (OAEPParameterSpec) params;
            this.oaepDigest = normalizeDigest(spec.getDigestAlgorithm());
            String mgfDigest = "SHA-1";
            AlgorithmParameterSpec mgfSpec = spec.getMGFParameters();
            if (mgfSpec instanceof MGF1ParameterSpec) {
                mgfDigest = ((MGF1ParameterSpec) mgfSpec).getDigestAlgorithm();
            }
            this.oaepMgfDigest = normalizeDigest(mgfDigest);
            PSource pSrc = spec.getPSource();
            if (pSrc instanceof PSource.PSpecified) {
                this.oaepLabel = ((PSource.PSpecified) pSrc).getValue();
            } else {
                this.oaepLabel = new byte[0];
            }
        } else if ("OAEP".equals(padding)) {
            this.oaepDigest = "SHA-1";
            this.oaepMgfDigest = "SHA-1";
            this.oaepLabel = new byte[0];
        }
        init(opmode, key, random);
    }

    private static String normalizeDigest(String name) {
        if (name == null) return "SHA-1";
        String n = name.trim().toUpperCase(java.util.Locale.ENGLISH);
        if (n.equals("SHA") || n.equals("SHA1") || n.equals("SHA-1")) return "SHA-1";
        if (n.equals("SHA256") || n.equals("SHA-256")) return "SHA-256";
        if (n.equals("SHA384") || n.equals("SHA-384")) return "SHA-384";
        if (n.equals("SHA512") || n.equals("SHA-512")) return "SHA-512";
        return name;
    }

    private static MessageDigest newDigest(String algorithm) {
        try {
            return MessageDigest.getInstance(algorithm);
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException("Missing digest " + algorithm, e);
        }
    }

    private static byte[] mgf1(byte[] seed, int length, String digestAlgorithm) {
        MessageDigest md = newDigest(digestAlgorithm);
        int hLen = md.getDigestLength();
        if (hLen <= 0) hLen = 20;
        byte[] out = new byte[length];
        int written = 0;
        int counter = 0;
        while (written < length) {
            md.reset();
            md.update(seed);
            md.update((byte) (counter >>> 24));
            md.update((byte) (counter >>> 16));
            md.update((byte) (counter >>> 8));
            md.update((byte) counter);
            byte[] block = md.digest();
            int take = Math.min(block.length, length - written);
            System.arraycopy(block, 0, out, written, take);
            written += take;
            counter++;
        }
        return out;
    }

    private static byte[] xor(byte[] a, byte[] b) {
        byte[] out = new byte[a.length];
        for (int i = 0; i < a.length; i++) out[i] = (byte) (a[i] ^ b[i]);
        return out;
    }

    @Override
    protected void engineInit(int opmode, Key key, AlgorithmParameters params,
                              SecureRandom random)
            throws InvalidKeyException, InvalidAlgorithmParameterException {
        if (params != null) {
            throw new InvalidAlgorithmParameterException("RSA cipher takes no parameters");
        }
        init(opmode, key, random);
    }

    private void init(int opmode, Key key, SecureRandom random) throws InvalidKeyException {
        if (key == null) throw new InvalidKeyException("null key");
        this.opmode = opmode;
        this.random = random != null ? random : new SecureRandom();
        this.primeP = null;
        this.primeQ = null;
        this.primeExponentP = null;
        this.primeExponentQ = null;
        this.crtCoefficient = null;
        this.buffered.reset();
        if (opmode == javax.crypto.Cipher.ENCRYPT_MODE
                || opmode == javax.crypto.Cipher.WRAP_MODE) {
            if (!(key instanceof RSAPublicKey)) {
                throw new InvalidKeyException("RSA encryption requires a public key");
            }
            RSAPublicKey pub = (RSAPublicKey) key;
            this.modulus = pub.getModulus();
            this.publicExponent = pub.getPublicExponent();
            this.privateExponent = null;
        } else if (opmode == javax.crypto.Cipher.DECRYPT_MODE
                || opmode == javax.crypto.Cipher.UNWRAP_MODE) {
            if (!(key instanceof RSAPrivateKey)) {
                throw new InvalidKeyException("RSA decryption requires a private key");
            }
            RSAPrivateKey pri = (RSAPrivateKey) key;
            this.modulus = pri.getModulus();
            this.privateExponent = pri.getPrivateExponent();
            this.publicExponent = null;
            if (pri instanceof RSAPrivateCrtKey) {
                RSAPrivateCrtKey crt = (RSAPrivateCrtKey) pri;
                if (crt.getPrimeP() != null && crt.getPrimeQ() != null
                        && crt.getPrimeExponentP() != null
                        && crt.getPrimeExponentQ() != null
                        && crt.getCrtCoefficient() != null) {
                    this.primeP = crt.getPrimeP();
                    this.primeQ = crt.getPrimeQ();
                    this.primeExponentP = crt.getPrimeExponentP();
                    this.primeExponentQ = crt.getPrimeExponentQ();
                    this.crtCoefficient = crt.getCrtCoefficient();
                }
            }
        } else {
            throw new InvalidKeyException("Unsupported opmode: " + opmode);
        }
        if (modulus == null || modulus.signum() <= 0) {
            throw new InvalidKeyException("Invalid RSA modulus");
        }
        if (this.publicExponent == null && this.privateExponent == null) {
            throw new InvalidKeyException("Invalid RSA key");
        }
        this.keyBytes = (positiveBitLength(modulus) + 7) / 8;
    }

    @Override
    protected byte[] engineUpdate(byte[] input, int inputOffset, int inputLen) {
        if (input != null && inputLen > 0) {
            buffered.write(input, inputOffset, inputLen);
        }
        return new byte[0];
    }

    @Override
    protected int engineUpdate(byte[] input, int inputOffset, int inputLen,
                               byte[] output, int outputOffset)
            throws ShortBufferException {
        if (input != null && inputLen > 0) {
            buffered.write(input, inputOffset, inputLen);
        }
        return 0;
    }

    @Override
    protected byte[] engineDoFinal(byte[] input, int inputOffset, int inputLen)
            throws IllegalBlockSizeException, BadPaddingException {
        if (input != null && inputLen > 0) {
            buffered.write(input, inputOffset, inputLen);
        }
        byte[] data = buffered.toByteArray();
        buffered.reset();
        if (keyBytes <= 0) throw new IllegalBlockSizeException("Cipher not initialized");
        if (opmode == javax.crypto.Cipher.ENCRYPT_MODE
                || opmode == javax.crypto.Cipher.WRAP_MODE) {
            return encrypt(data);
        }
        return decrypt(data);
    }

    @Override
    protected int engineDoFinal(byte[] input, int inputOffset, int inputLen,
                                byte[] output, int outputOffset)
            throws ShortBufferException, IllegalBlockSizeException, BadPaddingException {
        byte[] result = engineDoFinal(input, inputOffset, inputLen);
        if (output == null || output.length - outputOffset < result.length) {
            throw new ShortBufferException("Output buffer too short");
        }
        System.arraycopy(result, 0, output, outputOffset, result.length);
        return result.length;
    }

    private byte[] encrypt(byte[] data) throws IllegalBlockSizeException {
        if (padding.equals("OAEP")) {
            MessageDigest md = newDigest(oaepDigest);
            int hLen = md.getDigestLength();
            if (hLen <= 0) hLen = 20;
            int maxLen = keyBytes - 2 * hLen - 2;
            if (data.length > maxLen) {
                throw new IllegalBlockSizeException("Data must not be longer than "
                        + maxLen + " bytes");
            }
            byte[] lHash = md.digest(oaepLabel);
            byte[] db = new byte[keyBytes - hLen - 1];
            System.arraycopy(lHash, 0, db, 0, hLen);
            int psLen = db.length - hLen - data.length - 1;
            // PS is zero-filled; db is freshly zero-initialized.
            db[db.length - data.length - 1] = 0x01;
            System.arraycopy(data, 0, db, db.length - data.length, data.length);
            byte[] seed = new byte[hLen];
            random.nextBytes(seed);
            byte[] dbMask = mgf1(seed, db.length, oaepMgfDigest);
            byte[] maskedDb = xor(db, dbMask);
            byte[] seedMask = mgf1(maskedDb, hLen, oaepMgfDigest);
            byte[] maskedSeed = xor(seed, seedMask);
            byte[] block = new byte[keyBytes];
            System.arraycopy(maskedSeed, 0, block, 1, hLen);
            System.arraycopy(maskedDb, 0, block, 1 + hLen, maskedDb.length);
            BigInteger m = new BigInteger(1, block);
            BigInteger c = m.modPow(publicExponent, modulus);
            return toFixedLength(c, keyBytes);
        }
        if (data.length > keyBytes) {
            throw new IllegalBlockSizeException("Data must not be longer than "
                    + (keyBytes) + " bytes");
        }
        byte[] block = new byte[keyBytes];
        if (padding.equals("PKCS1Padding")) {
            int padLen = keyBytes - data.length - 3;
            if (padLen < 8) {
                throw new IllegalBlockSizeException("RSA block size too small");
            }
            block[0] = 0;
            block[1] = 2;
            byte[] ps = new byte[padLen];
            int filled = 0;
            while (filled < padLen) {
                random.nextBytes(ps);
                for (int i = 0; i < ps.length && filled < padLen; i++) {
                    if (ps[i] != 0) {
                        block[2 + filled] = ps[i];
                        filled++;
                    }
                }
            }
            block[2 + padLen] = 0;
            System.arraycopy(data, 0, block, 3 + padLen, data.length);
        } else {
            System.arraycopy(data, 0, block, keyBytes - data.length, data.length);
        }
        BigInteger m = new BigInteger(1, block);
        BigInteger c = m.modPow(publicExponent, modulus);
        return toFixedLength(c, keyBytes);
    }

    private byte[] decrypt(byte[] data) throws IllegalBlockSizeException, BadPaddingException {
        if (data.length != keyBytes) {
            throw new IllegalBlockSizeException("Ciphertext length must be " + keyBytes
                    + " bytes, got " + data.length);
        }
        BigInteger c = new BigInteger(1, data);
        if (c.compareTo(modulus) >= 0) {
            throw new BadPaddingException("Ciphertext representative out of range");
        }
        BigInteger m = privateOp(c);
        byte[] block = toFixedLength(m, keyBytes);
        if (padding.equals("NoPadding")) {
            return block;
        }
        if (padding.equals("OAEP")) {
            MessageDigest md = newDigest(oaepDigest);
            int hLen = md.getDigestLength();
            if (hLen <= 0) hLen = 20;
            if (block.length < 2 * hLen + 2 || block[0] != 0) {
                throw new BadPaddingException("Bad RSA OAEP padding");
            }
            byte[] maskedSeed = new byte[hLen];
            byte[] maskedDb = new byte[block.length - 1 - hLen];
            System.arraycopy(block, 1, maskedSeed, 0, hLen);
            System.arraycopy(block, 1 + hLen, maskedDb, 0, maskedDb.length);
            byte[] seedMask = mgf1(maskedDb, hLen, oaepMgfDigest);
            byte[] seed = xor(maskedSeed, seedMask);
            byte[] dbMask = mgf1(seed, maskedDb.length, oaepMgfDigest);
            byte[] db = xor(maskedDb, dbMask);
            byte[] lHash = md.digest(oaepLabel);
            int diff = 0;
            for (int i = 0; i < hLen; i++) diff |= db[i] ^ lHash[i];
            if (diff != 0) {
                throw new BadPaddingException("Bad RSA OAEP padding");
            }
            int sep = -1;
            for (int i = hLen; i < db.length; i++) {
                byte b = db[i];
                if (b == 0x01) {
                    sep = i;
                    break;
                }
                if (b != 0) {
                    throw new BadPaddingException("Bad RSA OAEP padding");
                }
            }
            if (sep < 0) {
                throw new BadPaddingException("Bad RSA OAEP padding");
            }
            byte[] out = new byte[db.length - sep - 1];
            System.arraycopy(db, sep + 1, out, 0, out.length);
            return out;
        }
        if (block[0] != 0 || block[1] != 2) {
            throw new BadPaddingException("Bad RSA PKCS1 padding");
        }
        int sep = -1;
        for (int i = 2; i < block.length; i++) {
            if (block[i] == 0) {
                sep = i;
                break;
            }
        }
        if (sep < 10) {
            throw new BadPaddingException("Bad RSA PKCS1 padding");
        }
        byte[] out = new byte[block.length - sep - 1];
        System.arraycopy(block, sep + 1, out, 0, out.length);
        return out;
    }
}