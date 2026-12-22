package sun.security.provider;

import java.io.ByteArrayOutputStream;
import java.security.AlgorithmParameters;
import java.security.InvalidAlgorithmParameterException;
import java.security.InvalidKeyException;
import java.security.Key;
import java.security.NoSuchAlgorithmException;
import java.security.SecureRandom;
import java.security.spec.AlgorithmParameterSpec;
import java.util.Locale;
import javax.crypto.BadPaddingException;
import javax.crypto.CipherSpi;
import javax.crypto.IllegalBlockSizeException;
import javax.crypto.NoSuchPaddingException;
import javax.crypto.ShortBufferException;
import javax.crypto.spec.IvParameterSpec;

/**
 * Pure-Java DES / 3DES (EDE) for ECB/CBC with PKCS5Padding/NoPadding。
 * Android 上由 Conscrypt 提供 DESede Cipher；安全 SDK 的本地加密链路使用
 * DESede/ECB/NoPadding。
 */
public final class DESedeCipherSpi extends CipherSpi {
    private static final int[] IP = {
        58,50,42,34,26,18,10,2,60,52,44,36,28,20,12,4,
        62,54,46,38,30,22,14,6,64,56,48,40,32,24,16,8,
        57,49,41,33,25,17,9,1,59,51,43,35,27,19,11,3,
        61,53,45,37,29,21,13,5,63,55,47,39,31,23,15,7
    };
    private static final int[] FP = {
        40,8,48,16,56,24,64,32,39,7,47,15,55,23,63,31,
        38,6,46,14,54,22,62,30,37,5,45,13,53,21,61,29,
        36,4,44,12,52,20,60,28,35,3,43,11,51,19,59,27,
        34,2,42,10,50,18,58,26,33,1,41,9,49,17,57,25
    };
    private static final int[] E = {
        32,1,2,3,4,5,4,5,6,7,8,9,8,9,10,11,
        12,13,12,13,14,15,16,17,16,17,18,19,20,21,20,21,
        22,23,24,25,24,25,26,27,28,29,28,29,30,31,32,1
    };
    private static final int[] P = {
        16,7,20,21,29,12,28,17,1,15,23,26,5,18,31,10,
        2,8,24,14,32,27,3,9,19,13,30,6,22,11,4,25
    };
    private static final int[] PC1 = {
        57,49,41,33,25,17,9,1,58,50,42,34,26,18,10,2,
        59,51,43,35,27,19,11,3,60,52,44,36,
        63,55,47,39,31,23,15,7,62,54,46,38,30,22,14,6,
        61,53,45,37,29,21,13,5,28,20,12,4
    };
    private static final int[] PC2 = {
        14,17,11,24,1,5,3,28,15,6,21,10,23,19,12,4,
        26,8,16,7,27,20,13,2,41,52,31,37,47,55,30,40,
        51,45,33,48,44,49,39,56,34,53,46,42,50,36,29,32
    };
    private static final int[] SHIFTS = {1,1,2,2,2,2,2,2,1,2,2,2,2,2,2,1};
    private static final int[][] S = {
        {
            14,4,13,1,2,15,11,8,3,10,6,12,5,9,0,7,
            0,15,7,4,14,2,13,1,10,6,12,11,9,5,3,8,
            4,1,14,8,13,6,2,11,15,12,9,7,3,10,5,0,
            15,12,8,2,4,9,1,7,5,11,3,14,10,0,6,13
        }, {
            15,1,8,14,6,11,3,4,9,7,2,13,12,0,5,10,
            3,13,4,7,15,2,8,14,12,0,1,10,6,9,11,5,
            0,14,7,11,10,4,13,1,5,8,12,6,9,3,2,15,
            13,8,10,1,3,15,4,2,11,6,7,12,0,5,14,9
        }, {
            10,0,9,14,6,3,15,5,1,13,12,7,11,4,2,8,
            13,7,0,9,3,4,6,10,2,8,5,14,12,11,15,1,
            13,6,4,9,8,15,3,0,11,1,2,12,5,10,14,7,
            1,10,13,0,6,9,8,7,4,15,14,3,11,5,2,12
        }, {
            7,13,14,3,0,6,9,10,1,2,8,5,11,12,4,15,
            13,8,11,5,6,15,0,3,4,7,2,12,1,10,14,9,
            10,6,9,0,12,11,7,13,15,1,3,14,5,2,8,4,
            3,15,0,6,10,1,13,8,9,4,5,11,12,7,2,14
        }, {
            2,12,4,1,7,10,11,6,8,5,3,15,13,0,14,9,
            14,11,2,12,4,7,13,1,5,0,15,10,3,9,8,6,
            4,2,1,11,10,13,7,8,15,9,12,5,6,3,0,14,
            11,8,12,7,1,14,2,13,6,15,0,9,10,4,5,3
        }, {
            12,1,10,15,9,2,6,8,0,13,3,4,14,7,5,11,
            10,15,4,2,7,12,9,5,6,1,13,14,0,11,3,8,
            9,14,15,5,2,8,12,3,7,0,4,10,1,13,11,6,
            4,3,2,12,9,5,15,10,11,14,1,7,6,0,8,13
        }, {
            4,11,2,14,15,0,8,13,3,12,9,7,5,10,6,1,
            13,0,11,7,4,9,1,10,14,3,5,12,2,15,8,6,
            1,4,11,13,12,3,7,14,10,15,6,8,0,5,9,2,
            6,11,13,8,1,4,10,7,9,5,0,15,14,2,3,12
        }, {
            13,2,8,4,6,15,11,1,10,9,3,14,5,0,12,7,
            1,15,13,8,10,3,7,4,12,5,6,11,0,14,9,2,
            7,11,4,1,9,12,14,2,0,6,10,13,15,3,5,8,
            2,1,14,7,4,10,8,13,15,12,9,0,3,5,6,11
        }
    };

    private int opmode;
    private String mode = "ECB";
    private String padding = "PKCS5Padding";
    private byte[] iv;
    private long[][] subkeys; // 3 keys x 16 rounds x 48-bit
    private final ByteArrayOutputStream buffered = new ByteArrayOutputStream();

    private static long permute(long input, int inBits, int[] table) {
        long out = 0;
        for (int i = 0; i < table.length; i++) {
            out = (out << 1) | ((input >>> (inBits - table[i])) & 1L);
        }
        return out;
    }

    private static long[] keySchedule(byte[] key8) {
        long key = 0;
        for (int i = 0; i < 8; i++) key = (key << 8) | (key8[i] & 0xffL);
        long pc1 = permute(key, 64, PC1);
        int c = (int) (pc1 >>> 28) & 0x0fffffff;
        int d = (int) pc1 & 0x0fffffff;
        long[] sub = new long[16];
        for (int r = 0; r < 16; r++) {
            int s = SHIFTS[r];
            c = ((c << s) | (c >>> (28 - s))) & 0x0fffffff;
            d = ((d << s) | (d >>> (28 - s))) & 0x0fffffff;
            long cd = ((long) c << 28) | d;
            sub[r] = permute(cd, 56, PC2);
        }
        return sub;
    }

    private void expandKey(byte[] key) throws InvalidKeyException {
        if (key == null) throw new InvalidKeyException("null key");
        byte[] k = key;
        if (key.length == 16) {
            k = new byte[24];
            System.arraycopy(key, 0, k, 0, 16);
            System.arraycopy(key, 0, k, 16, 8);
        } else if (key.length != 24) {
            throw new InvalidKeyException("DESede key must be 16 or 24 bytes");
        }
        byte[] k1 = new byte[8], k2 = new byte[8], k3 = new byte[8];
        System.arraycopy(k, 0, k1, 0, 8);
        System.arraycopy(k, 8, k2, 0, 8);
        System.arraycopy(k, 16, k3, 0, 8);
        subkeys = new long[3][];
        subkeys[0] = keySchedule(k1);
        subkeys[1] = keySchedule(k2);
        subkeys[2] = keySchedule(k3);
    }

    private void crypt(byte[] data, boolean encrypt, byte[] out) {
        boolean cbc = "CBC".equals(mode);
        boolean pkcs = !"NoPadding".equals(padding);
        byte[] chain = cbc ? (iv == null ? new byte[8] : iv.clone()) : null;
        for (int off = 0; off < data.length; off += 8) {
            byte[] in = new byte[8];
            System.arraycopy(data, off, in, 0, 8);
            if (encrypt && cbc) {
                for (int i = 0; i < 8; i++) in[i] ^= chain[i];
            }
            byte[] block = des3Block(in, encrypt);
            if (!encrypt && cbc) {
                for (int i = 0; i < 8; i++) out[off + i] = (byte) (block[i] ^ chain[i]);
                System.arraycopy(data, off, chain, 0, 8);
            } else {
                System.arraycopy(block, 0, out, off, 8);
                if (encrypt && cbc) System.arraycopy(block, 0, chain, 0, 8);
            }
        }
        if (!encrypt && pkcs) {
            int pad = out[out.length - 1] & 0xff;
            if (pad < 1 || pad > 8 || pad > out.length)
                throw new BadPaddingRuntime("bad PKCS5 padding");
            for (int i = out.length - pad; i < out.length; i++) {
                if ((out[i] & 0xff) != pad) throw new BadPaddingRuntime("bad PKCS5 padding");
            }
        }
    }

    /** Thrown from crypt and converted to checked BadPaddingException at API boundary. */
    private static final class BadPaddingRuntime extends RuntimeException {
        BadPaddingRuntime(String m) { super(m); }
    }

    private byte[] des3Block(byte[] in, boolean encrypt) {
        long block = 0;
        for (int i = 0; i < 8; i++) block = (block << 8) | (in[i] & 0xffL);
        if (encrypt) {
            block = des64(block, subkeys[0], false);
            block = des64(block, subkeys[1], true);
            block = des64(block, subkeys[2], false);
        } else {
            block = des64(block, subkeys[2], true);
            block = des64(block, subkeys[1], false);
            block = des64(block, subkeys[0], true);
        }
        byte[] out = new byte[8];
        for (int i = 7; i >= 0; i--) {
            out[i] = (byte) block;
            block >>>= 8;
        }
        return out;
    }

    private static long des64(long input, long[] sub, boolean decrypt) {
        long ip = permute(input, 64, IP);
        int l = (int) (ip >>> 32);
        int r = (int) ip;
        for (int round = 0; round < 16; round++) {
            int k = decrypt ? 15 - round : round;
            long e = permute(r & 0xffffffffL, 32, E);
            long x = e ^ sub[k];
            int out = 0;
            for (int j = 0; j < 8; j++) {
                int six = (int) ((x >>> (42 - 6 * j)) & 0x3f);
                int row = ((six & 0x20) >>> 4) | (six & 1);
                int col = (six >>> 1) & 0x0f;
                out = (out << 4) | S[j][row * 16 + col];
            }
            int f = (int) permute(out & 0xffffffffL, 32, P);
            int t = l;
            l = r;
            r = t ^ f;
        }
        long pre = ((long) r << 32) | (l & 0xffffffffL);
        return permute(pre, 64, FP);
    }

    private byte[] doCipher(byte[] input) throws IllegalBlockSizeException, BadPaddingException {
        if (subkeys == null) throw new IllegalStateException("Cipher not initialized");
        boolean encrypt = opmode == javax.crypto.Cipher.ENCRYPT_MODE;
        boolean pkcs = !"NoPadding".equals(padding);
        byte[] data;
        if (encrypt && pkcs) {
            int pad = 8 - (input.length % 8);
            data = new byte[input.length + pad];
            System.arraycopy(input, 0, data, 0, input.length);
            for (int i = input.length; i < data.length; i++) data[i] = (byte) pad;
        } else {
            if (input.length % 8 != 0)
                throw new IllegalBlockSizeException("input length not multiple of 8");
            data = input;
        }
        byte[] out = new byte[data.length];
        try {
            crypt(data, encrypt, out);
        } catch (BadPaddingRuntime e) {
            throw new BadPaddingException(e.getMessage());
        }
        if (!encrypt && pkcs) {
            int pad = out[out.length - 1] & 0xff;
            byte[] trimmed = new byte[out.length - pad];
            System.arraycopy(out, 0, trimmed, 0, trimmed.length);
            return trimmed;
        }
        return out;
    }

    @Override protected void engineSetMode(String m) throws NoSuchAlgorithmException {
        if (!"CBC".equalsIgnoreCase(m) && !"ECB".equalsIgnoreCase(m))
            throw new NoSuchAlgorithmException("unsupported DESede mode " + m);
        mode = m.toUpperCase(Locale.ENGLISH);
    }
    @Override protected void engineSetPadding(String p) throws NoSuchPaddingException {
        if (!"PKCS5Padding".equalsIgnoreCase(p) && !"PKCS7Padding".equalsIgnoreCase(p)
                && !"NoPadding".equalsIgnoreCase(p))
            throw new NoSuchPaddingException("unsupported DESede padding " + p);
        padding = p;
    }
    @Override protected int engineGetBlockSize() { return 8; }
    @Override protected int engineGetOutputSize(int inputLen) {
        int total = buffered.size() + inputLen;
        if (opmode == javax.crypto.Cipher.ENCRYPT_MODE) return total + 8;
        return total;
    }
    @Override protected byte[] engineGetIV() { return iv == null ? null : iv.clone(); }
    @Override protected AlgorithmParameters engineGetParameters() { return null; }

    private void initKey(int op, Key key, byte[] ivBytes) throws InvalidKeyException {
        expandKey(key.getEncoded());
        opmode = op;
        iv = ivBytes == null ? null : ivBytes.clone();
        buffered.reset();
    }
    @Override protected void engineInit(int op, Key key, SecureRandom random) throws InvalidKeyException {
        if ("CBC".equals(mode)) throw new InvalidKeyException("CBC requires IV");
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
        if ("CBC".equals(mode) && (ivBytes == null || ivBytes.length != 8))
            throw new InvalidAlgorithmParameterException("CBC requires 8-byte IV");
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
        if ("CBC".equals(mode) && (ivBytes == null || ivBytes.length != 8))
            throw new InvalidAlgorithmParameterException("CBC requires 8-byte IV");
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
        return doCipher(all);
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
