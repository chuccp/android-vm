package sun.security.provider;

import java.io.ByteArrayOutputStream;
import java.security.AlgorithmParameters;
import java.security.InvalidAlgorithmParameterException;
import java.security.InvalidKeyException;
import java.security.Key;
import java.security.NoSuchAlgorithmException;
import java.security.SecureRandom;
import java.security.spec.AlgorithmParameterSpec;

import javax.crypto.BadPaddingException;
import javax.crypto.CipherSpi;
import javax.crypto.IllegalBlockSizeException;
import javax.crypto.NoSuchPaddingException;
import javax.crypto.ShortBufferException;
import javax.crypto.spec.IvParameterSpec;

/** Pure-Java AES (128/192/256) for CBC/ECB with PKCS5/PKCS7/NoPadding. */
public final class AesCipherSpi extends CipherSpi {
    private static final int[] SBOX = {
        0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
        0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
        0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
        0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
        0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
        0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
        0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
        0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
        0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
        0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
        0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
        0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
        0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
        0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
        0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
        0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
    };
    private static final int[] INV_SBOX = new int[256];
    static {
        for (int i = 0; i < 256; i++) INV_SBOX[SBOX[i] & 0xff] = i;
    }

    private int opmode;
    private int[] roundKeys;
    private int rounds;
    private String mode = "ECB";
    private String padding = "PKCS5Padding";
    private byte[] iv;
    private final ByteArrayOutputStream buffered = new ByteArrayOutputStream();

    private static int xtime(int a) {
        a <<= 1;
        if ((a & 0x100) != 0) a ^= 0x11b;
        return a & 0xff;
    }
    private static int mul(int a, int b) {
        int r = 0;
        while (b != 0) {
            if ((b & 1) != 0) r ^= a;
            a = xtime(a);
            b >>>= 1;
        }
        return r & 0xff;
    }
    private static int subWord(int w) {
        return ((SBOX[(w >>> 24) & 0xff] << 24)
                | (SBOX[(w >>> 16) & 0xff] << 16)
                | (SBOX[(w >>> 8) & 0xff] << 8)
                | SBOX[w & 0xff]) & 0xffffffff;
    }
    private static int rotWord(int w) {
        return ((w << 8) | (w >>> 24)) & 0xffffffff;
    }

    private void expandKey(byte[] key) throws InvalidKeyException {
        int nk = key.length / 4;
        if (nk != 4 && nk != 6 && nk != 8)
            throw new InvalidKeyException("AES key must be 16/24/32 bytes");
        rounds = nk + 6;
        int total = 4 * (rounds + 1);
        roundKeys = new int[total];
        int rcon = 1;
        for (int i = 0; i < nk; i++) {
            roundKeys[i] = ((key[4 * i] & 0xff) << 24)
                    | ((key[4 * i + 1] & 0xff) << 16)
                    | ((key[4 * i + 2] & 0xff) << 8)
                    | (key[4 * i + 3] & 0xff);
        }
        for (int i = nk; i < total; i++) {
            int temp = roundKeys[i - 1];
            if (i % nk == 0) {
                temp = subWord(rotWord(temp)) ^ (rcon << 24);
                rcon = xtime(rcon);
            } else if (nk > 6 && i % nk == 4) {
                temp = subWord(temp);
            }
            roundKeys[i] = roundKeys[i - nk] ^ temp;
        }
    }

    private void addRoundKey(int[] st, int round) {
        int base = round * 4;
        for (int c = 0; c < 4; c++) {
            int k = roundKeys[base + c];
            st[4 * c] ^= (k >>> 24) & 0xff;
            st[4 * c + 1] ^= (k >>> 16) & 0xff;
            st[4 * c + 2] ^= (k >>> 8) & 0xff;
            st[4 * c + 3] ^= k & 0xff;
        }
    }
    private void encryptBlock(byte[] in, int off, byte[] out, int outOff) {
        int[] st = new int[16];
        for (int i = 0; i < 16; i++) st[i] = in[off + i] & 0xff;
        addRoundKey(st, 0);
        for (int round = 1; round <= rounds; round++) {
            for (int i = 0; i < 16; i++) st[i] = SBOX[st[i]];
            // ShiftRows (state column-major: index = 4*col + row)
            int t;
            t = st[1]; st[1] = st[5]; st[5] = st[9]; st[9] = st[13]; st[13] = t;
            t = st[2]; st[2] = st[10]; st[10] = t;
            t = st[6]; st[6] = st[14]; st[14] = t;
            t = st[15]; st[15] = st[11]; st[11] = st[7]; st[7] = st[3]; st[3] = t;
            if (round != rounds) {
                for (int c = 0; c < 4; c++) {
                    int i = 4 * c;
                    int a0 = st[i], a1 = st[i + 1], a2 = st[i + 2], a3 = st[i + 3];
                    st[i] = mul(a0, 2) ^ mul(a1, 3) ^ a2 ^ a3;
                    st[i + 1] = a0 ^ mul(a1, 2) ^ mul(a2, 3) ^ a3;
                    st[i + 2] = a0 ^ a1 ^ mul(a2, 2) ^ mul(a3, 3);
                    st[i + 3] = mul(a0, 3) ^ a1 ^ a2 ^ mul(a3, 2);
                }
            }
            addRoundKey(st, round);
        }
        for (int i = 0; i < 16; i++) out[outOff + i] = (byte) st[i];
    }
    private void decryptBlock(byte[] in, int off, byte[] out, int outOff) {
        int[] st = new int[16];
        for (int i = 0; i < 16; i++) st[i] = in[off + i] & 0xff;
        addRoundKey(st, rounds);
        for (int round = rounds - 1; round >= 0; round--) {
            // InvShiftRows
            int t;
            t = st[13]; st[13] = st[9]; st[9] = st[5]; st[5] = st[1]; st[1] = t;
            t = st[2]; st[2] = st[10]; st[10] = t;
            t = st[6]; st[6] = st[14]; st[14] = t;
            t = st[3]; st[3] = st[7]; st[7] = st[11]; st[11] = st[15]; st[15] = t;
            for (int i = 0; i < 16; i++) st[i] = INV_SBOX[st[i]];
            addRoundKey(st, round);
            if (round != 0) {
                for (int c = 0; c < 4; c++) {
                    int i = 4 * c;
                    int a0 = st[i], a1 = st[i + 1], a2 = st[i + 2], a3 = st[i + 3];
                    st[i] = mul(a0, 14) ^ mul(a1, 11) ^ mul(a2, 13) ^ mul(a3, 9);
                    st[i + 1] = mul(a0, 9) ^ mul(a1, 14) ^ mul(a2, 11) ^ mul(a3, 13);
                    st[i + 2] = mul(a0, 13) ^ mul(a1, 9) ^ mul(a2, 14) ^ mul(a3, 11);
                    st[i + 3] = mul(a0, 11) ^ mul(a1, 13) ^ mul(a2, 9) ^ mul(a3, 14);
                }
            }
        }
        for (int i = 0; i < 16; i++) out[outOff + i] = (byte) st[i];
    }

    private void updateCfbRegister(byte[] reg, byte[] src, int srcOff, int n) {
        if (n >= 16) {
            System.arraycopy(src, srcOff, reg, 0, 16);
        } else {
            System.arraycopy(reg, n, reg, 0, 16 - n);
            System.arraycopy(src, srcOff, reg, 16 - n, n);
        }
    }

    private byte[] cryptCfb(byte[] input, boolean encrypt, boolean pkcs)
            throws IllegalBlockSizeException, BadPaddingException {
        byte[] data;
        if (encrypt) {
            if (pkcs) {
                int pad = 16 - (input.length % 16);
                data = new byte[input.length + pad];
                System.arraycopy(input, 0, data, 0, input.length);
                for (int i = input.length; i < data.length; i++) data[i] = (byte) pad;
            } else {
                data = input;
            }
        } else {
            if (pkcs && (input.length == 0 || (input.length % 16) != 0))
                throw new IllegalBlockSizeException("input not block aligned");
            data = input;
        }
        if (iv == null || iv.length != 16) throw new IllegalStateException("CFB IV missing");
        int seg = "CFB8".equals(mode) ? 1 : 16;
        byte[] reg = iv.clone();
        byte[] ks = new byte[16];
        byte[] out = new byte[data.length];
        int off = 0;
        while (off < data.length) {
            encryptBlock(reg, 0, ks, 0);
            int n = Math.min(seg, data.length - off);
            if (encrypt) {
                byte[] ct = new byte[n];
                for (int i = 0; i < n; i++) ct[i] = (byte) (data[off + i] ^ ks[i]);
                System.arraycopy(ct, 0, out, off, n);
                updateCfbRegister(reg, ct, 0, n);
            } else {
                for (int i = 0; i < n; i++) out[off + i] = (byte) (data[off + i] ^ ks[i]);
                updateCfbRegister(reg, data, off, n);
            }
            off += n;
        }
        if (!encrypt && pkcs) {
            int pad = out[out.length - 1] & 0xff;
            if (pad < 1 || pad > 16 || pad > out.length)
                throw new BadPaddingException("bad PKCS5 padding");
            for (int i = out.length - pad; i < out.length; i++) {
                if ((out[i] & 0xff) != pad) throw new BadPaddingException("bad PKCS5 padding");
            }
            byte[] trimmed = new byte[out.length - pad];
            System.arraycopy(out, 0, trimmed, 0, trimmed.length);
            return trimmed;
        }
        return out;
    }

    private byte[] crypt(byte[] input, boolean encrypt)
            throws IllegalBlockSizeException, BadPaddingException {
        boolean pkcs = !"NoPadding".equalsIgnoreCase(padding);
        if ("CFB".equals(mode) || "CFB8".equals(mode)) return cryptCfb(input, encrypt, pkcs);
        byte[] data;
        if (encrypt) {
            if (pkcs) {
                int pad = 16 - (input.length % 16);
                data = new byte[input.length + pad];
                System.arraycopy(input, 0, data, 0, input.length);
                for (int i = input.length; i < data.length; i++) data[i] = (byte) pad;
            } else {
                if ((input.length % 16) != 0) throw new IllegalBlockSizeException("input not block aligned");
                data = input;
            }
        } else {
            if (input.length == 0 || (input.length % 16) != 0)
                throw new IllegalBlockSizeException("input not block aligned");
            data = input;
        }
        byte[] out = new byte[data.length];
        boolean cbc = "CBC".equalsIgnoreCase(mode);
        byte[] chain = new byte[16];
        if (cbc) {
            if (iv == null || iv.length != 16) throw new IllegalStateException("CBC IV missing");
            System.arraycopy(iv, 0, chain, 0, 16);
        }
        byte[] block = new byte[16];
        for (int off = 0; off < data.length; off += 16) {
            if (encrypt) {
                if (cbc) for (int i = 0; i < 16; i++) block[i] = (byte) (data[off + i] ^ chain[i]);
                else System.arraycopy(data, off, block, 0, 16);
                encryptBlock(block, 0, out, off);
                if (cbc) System.arraycopy(out, off, chain, 0, 16);
            } else {
                byte[] ct = new byte[16];
                System.arraycopy(data, off, ct, 0, 16);
                decryptBlock(ct, 0, block, 0);
                if (cbc) {
                    for (int i = 0; i < 16; i++) out[off + i] = (byte) (block[i] ^ chain[i]);
                    System.arraycopy(ct, 0, chain, 0, 16);
                } else {
                    System.arraycopy(block, 0, out, off, 16);
                }
            }
        }
        if (!encrypt && pkcs) {
            int pad = out[out.length - 1] & 0xff;
            if (pad < 1 || pad > 16 || pad > out.length)
                throw new BadPaddingException("bad PKCS5 padding");
            for (int i = out.length - pad; i < out.length; i++) {
                if ((out[i] & 0xff) != pad) throw new BadPaddingException("bad PKCS5 padding");
            }
            byte[] trimmed = new byte[out.length - pad];
            System.arraycopy(out, 0, trimmed, 0, trimmed.length);
            return trimmed;
        }
        return out;
    }

    @Override protected void engineSetMode(String m) throws NoSuchAlgorithmException {
        if (!"CBC".equalsIgnoreCase(m) && !"ECB".equalsIgnoreCase(m)
                && !"CFB".equalsIgnoreCase(m) && !"CFB8".equalsIgnoreCase(m))
            throw new NoSuchAlgorithmException("unsupported AES mode " + m);
        mode = m.toUpperCase(java.util.Locale.ENGLISH);
    }
    @Override protected void engineSetPadding(String p) throws NoSuchPaddingException {
        if (!"PKCS5Padding".equalsIgnoreCase(p) && !"PKCS7Padding".equalsIgnoreCase(p)
                && !"NoPadding".equalsIgnoreCase(p))
            throw new NoSuchPaddingException("unsupported AES padding " + p);
        padding = p;
    }
    @Override protected int engineGetBlockSize() { return 16; }
    @Override protected int engineGetOutputSize(int inputLen) {
        int total = buffered.size() + inputLen;
        if (opmode == javax.crypto.Cipher.ENCRYPT_MODE) return total + 16;
        return total;
    }
    @Override protected byte[] engineGetIV() { return iv == null ? null : iv.clone(); }
    @Override protected AlgorithmParameters engineGetParameters() { return null; }

    private void initKey(int op, Key key, byte[] ivBytes) throws InvalidKeyException {
        if (key == null) throw new InvalidKeyException("null key");
        byte[] encoded = key.getEncoded();
        if (encoded == null) throw new InvalidKeyException("key has no encoding");
        expandKey(encoded);
        opmode = op;
        iv = ivBytes == null ? null : ivBytes.clone();
        buffered.reset();
    }
    @Override protected void engineInit(int op, Key key, SecureRandom random) throws InvalidKeyException {
        if ("CBC".equalsIgnoreCase(mode) || "CFB".equalsIgnoreCase(mode) || "CFB8".equalsIgnoreCase(mode))
            throw new InvalidKeyException("CBC/CFB requires IV");
        initKey(op, key, null);
    }
    @Override protected void engineInit(int op, Key key, AlgorithmParameterSpec params, SecureRandom random)
            throws InvalidKeyException, InvalidAlgorithmParameterException {
        byte[] ivBytes = null;
        if (params != null) {
            if (!(params instanceof IvParameterSpec))
                throw new InvalidAlgorithmParameterException("expected IvParameterSpec");
            ivBytes = ((IvParameterSpec) params).getIV();
        }
        if (("CBC".equalsIgnoreCase(mode) || "CFB".equalsIgnoreCase(mode) || "CFB8".equalsIgnoreCase(mode))
                && (ivBytes == null || ivBytes.length != 16))
            throw new InvalidAlgorithmParameterException("CBC/CFB requires 16-byte IV");
        initKey(op, key, ivBytes);
    }
    @Override protected void engineInit(int op, Key key, AlgorithmParameters params, SecureRandom random)
            throws InvalidKeyException, InvalidAlgorithmParameterException {
        byte[] ivBytes = null;
        if (params != null) {
            try {
                AlgorithmParameterSpec spec = params.getParameterSpec(IvParameterSpec.class);
                if (spec instanceof IvParameterSpec) ivBytes = ((IvParameterSpec) spec).getIV();
            } catch (Exception e) {
                throw new InvalidAlgorithmParameterException(e);
            }
        }
        if (("CBC".equalsIgnoreCase(mode) || "CFB".equalsIgnoreCase(mode) || "CFB8".equalsIgnoreCase(mode))
                && (ivBytes == null || ivBytes.length != 16))
            throw new InvalidAlgorithmParameterException("CBC/CFB requires 16-byte IV");
        initKey(op, key, ivBytes);
    }
    @Override protected byte[] engineUpdate(byte[] input, int inputOffset, int inputLen) {
        if (inputLen > 0) buffered.write(input, inputOffset, inputLen);
        return new byte[0];
    }
    @Override protected int engineUpdate(byte[] input, int inputOffset, int inputLen, byte[] output, int outputOffset) {
        if (inputLen > 0) buffered.write(input, inputOffset, inputLen);
        return 0;
    }
    @Override protected byte[] engineDoFinal(byte[] input, int inputOffset, int inputLen)
            throws IllegalBlockSizeException, BadPaddingException {
        if (input != null && inputLen > 0) buffered.write(input, inputOffset, inputLen);
        byte[] all = buffered.toByteArray();
        buffered.reset();
        return crypt(all, opmode == javax.crypto.Cipher.ENCRYPT_MODE);
    }
    @Override protected int engineDoFinal(byte[] input, int inputOffset, int inputLen,
            byte[] output, int outputOffset) throws ShortBufferException, IllegalBlockSizeException, BadPaddingException {
        byte[] out = engineDoFinal(input, inputOffset, inputLen);
        if (output.length - outputOffset < out.length)
            throw new ShortBufferException("output buffer too small");
        System.arraycopy(out, 0, output, outputOffset, out.length);
        return out.length;
    }
}
