package android.util;

/** Guest side android.util.Base64 matching AOSP flags on top of java.util.Base64. */
public class Base64 {
    public static final int DEFAULT = 0;
    public static final int NO_PADDING = 1;
    public static final int NO_WRAP = 2;
    public static final int CRLF = 4;
    public static final int URL_SAFE = 8;
    public static final int NO_CLOSE = 16;

    private Base64() {
    }

    private static java.util.Base64.Encoder encoder(int flags) {
        boolean urlSafe = (flags & URL_SAFE) != 0;
        boolean noPadding = (flags & NO_PADDING) != 0;
        boolean noWrap = (flags & NO_WRAP) != 0;
        java.util.Base64.Encoder e;
        if (urlSafe) {
            e = java.util.Base64.getUrlEncoder();
        } else if (noWrap) {
            e = java.util.Base64.getEncoder();
        } else {
            e = java.util.Base64.getMimeEncoder(76, ((flags & CRLF) != 0 ? "\r\n" : "\n").getBytes());
        }
        return noPadding ? e.withoutPadding() : e;
    }

    private static java.util.Base64.Decoder decoder(int flags) {
        return (flags & URL_SAFE) != 0
                ? java.util.Base64.getUrlDecoder()
                : java.util.Base64.getMimeDecoder();
    }

    public static byte[] encode(byte[] input, int flags) {
        return encode(input, 0, input == null ? 0 : input.length, flags);
    }

    public static byte[] encode(byte[] input, int offset, int len, int flags) {
        if (input == null) throw new NullPointerException("input == null");
        if (len < 0 || offset < 0 || offset + len > input.length) {
            throw new ArrayIndexOutOfBoundsException();
        }
        byte[] data = new byte[len];
        System.arraycopy(input, offset, data, 0, len);
        return encoder(flags).encode(data);
    }

    public static String encodeToString(byte[] input, int flags) {
        return new String(encode(input, flags));
    }

    public static String encodeToString(byte[] input, int offset, int len, int flags) {
        return new String(encode(input, offset, len, flags));
    }

    public static byte[] decode(String str, int flags) {
        if (str == null) throw new NullPointerException("str == null");
        return decoder(flags).decode(str);
    }

    public static byte[] decode(byte[] input, int flags) {
        if (input == null) throw new NullPointerException("input == null");
        return decode(input, 0, input.length, flags);
    }

    public static byte[] decode(byte[] input, int offset, int len, int flags) {
        if (input == null) throw new NullPointerException("input == null");
        if (len < 0 || offset < 0 || offset + len > input.length) {
            throw new ArrayIndexOutOfBoundsException();
        }
        byte[] data = new byte[len];
        System.arraycopy(input, offset, data, 0, len);
        return decoder(flags).decode(data);
    }
}
