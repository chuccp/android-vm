package android.content.pm;

/**
 * AOSP android.content.pm.Signature：签名证书字节的包装。
 *
 * <p>{@link #toCharsString()} 按 AOSP 把证书字节编码成十六进制串（签名比对/上报的
 * 常用形态）；{@link #equals(Object)} 按字节内容比较。
 */
public class Signature {
    private byte[] mSignature;

    public Signature(byte[] signature) {
        mSignature = signature == null ? new byte[0] : signature.clone();
    }

    public byte[] toByteArray() {
        return mSignature == null ? new byte[0] : mSignature.clone();
    }

    private static final char[] HEX = "0123456789abcdef".toCharArray();

    /** AOSP 同形：证书字节的十六进制串。 */
    public String toCharsString() {
        byte[] bytes = toByteArray();
        char[] out = new char[bytes.length * 2];
        for (int i = 0; i < bytes.length; i++) {
            int v = bytes[i] & 0xFF;
            out[i * 2] = HEX[v >>> 4];
            out[i * 2 + 1] = HEX[v & 0x0F];
        }
        return new String(out);
    }

    @Override
    public String toString() {
        return toCharsString();
    }

    @Override
    public boolean equals(Object obj) {
        if (this == obj) return true;
        if (!(obj instanceof Signature)) return false;
        byte[] other = ((Signature) obj).toByteArray();
        byte[] self = toByteArray();
        if (self.length != other.length) return false;
        for (int i = 0; i < self.length; i++) {
            if (self[i] != other[i]) return false;
        }
        return true;
    }

    @Override
    public int hashCode() {
        byte[] self = toByteArray();
        int hash = 0;
        for (byte b : self) {
            hash = 31 * hash + b;
        }
        return hash;
    }
}
