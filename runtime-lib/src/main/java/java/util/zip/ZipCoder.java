package java.util.zip;

import java.nio.ByteBuffer;
import java.nio.CharBuffer;
import java.nio.charset.Charset;
import java.nio.charset.CharsetDecoder;
import java.nio.charset.CharsetEncoder;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.CodingErrorAction;

import sun.nio.cs.UTF_8;

class ZipCoder {

    private static final jdk.internal.misc.JavaLangAccess JLA =
        jdk.internal.misc.SharedSecrets.getJavaLangAccess();

    static final class UTF8 extends ZipCoder {

        UTF8(Charset utf8) {
            super(utf8);
        }

        @Override
        boolean isUTF8() {
            return true;
        }

        @Override
        String toString(byte[] ba, int off, int length) {
            return decodeUtf8(ba, off, length);
        }

        @Override
        byte[] getBytes(String s) {
            return JLA.getBytesUTF8NoRepl(s);
        }
    }

    private static ZipCoder utf8 = new UTF8(UTF_8.INSTANCE);

    public static ZipCoder get(Charset charset) {
        if (charset == UTF_8.INSTANCE)
            return utf8;
        return new ZipCoder(charset);
    }

    String toString(byte[] ba, int off, int length) {
        try {
            return decoder().decode(ByteBuffer.wrap(ba, off, length)).toString();
        } catch (CharacterCodingException x) {
            throw new IllegalArgumentException(x);
        }
    }

    String toString(byte[] ba, int length) {
        return toString(ba, 0, length);
    }

    String toString(byte[] ba) {
        return toString(ba, 0, ba.length);
    }

    byte[] getBytes(String s) {
        try {
            ByteBuffer bb = encoder().encode(CharBuffer.wrap(s));
            int pos = bb.position();
            int limit = bb.limit();
            if (bb.hasArray() && pos == 0 && limit == bb.capacity()) {
                return bb.array();
            }
            byte[] bytes = new byte[bb.limit() - bb.position()];
            bb.get(bytes);
            return bytes;
        } catch (CharacterCodingException x) {
            throw new IllegalArgumentException(x);
        }
    }

    byte[] getBytesUTF8(String s) {
        return utf8.getBytes(s);
    }

    static String toStringUTF8(byte[] ba, int len) {
        return utf8.toString(ba, 0, len);
    }

    static String toStringUTF8(byte[] ba, int off, int len) {
        return decodeUtf8(ba, off, len);
    }

    static String decodeUtf8(byte[] bytes, int offset, int length) {
        char[] chars = new char[length];
        int count = 0;
        int index = offset;
        int end = offset + length;
        while (index < end) {
            int first = bytes[index++] & 0xff;
            if (first < 0x80) {
                chars[count++] = (char) first;
                continue;
            }
            int cp;
            int extra;
            int min;
            if ((first & 0xe0) == 0xc0) {
                cp = first & 0x1f;
                extra = 1;
                min = 0x80;
            } else if ((first & 0xf0) == 0xe0) {
                cp = first & 0x0f;
                extra = 2;
                min = 0x800;
            } else if ((first & 0xf8) == 0xf0) {
                cp = first & 0x07;
                extra = 3;
                min = 0x10000;
            } else {
                chars[count++] = '\ufffd';
                continue;
            }
            if (index + extra > end) {
                chars[count++] = '\ufffd';
                break;
            }
            boolean valid = true;
            for (int i = 0; i < extra; i++) {
                int next = bytes[index + i] & 0xff;
                if ((next & 0xc0) != 0x80) {
                    valid = false;
                    break;
                }
                cp = (cp << 6) | (next & 0x3f);
            }
            if (!valid || cp < min || cp > 0x10ffff ||
                    (cp >= 0xd800 && cp <= 0xdfff)) {
                chars[count++] = '\ufffd';
                if (!valid) {
                    index++;
                } else {
                    index += extra;
                }
                continue;
            }
            index += extra;
            if (cp > 0xffff) {
                cp -= 0x10000;
                chars[count++] = (char) (0xd800 + (cp >> 10));
                chars[count++] = (char) (0xdc00 + (cp & 0x3ff));
            } else {
                chars[count++] = (char) cp;
            }
        }
        return new String(chars, 0, count);
    }

    boolean isUTF8() {
        return false;
    }

    private Charset cs;
    private CharsetDecoder dec;
    private CharsetEncoder enc;

    private ZipCoder(Charset cs) {
        this.cs = cs;
    }

    protected CharsetDecoder decoder() {
        if (dec == null) {
            dec = cs.newDecoder()
              .onMalformedInput(CodingErrorAction.REPORT)
              .onUnmappableCharacter(CodingErrorAction.REPORT);
        }
        return dec;
    }

    protected CharsetEncoder encoder() {
        if (enc == null) {
            enc = cs.newEncoder()
              .onMalformedInput(CodingErrorAction.REPORT)
              .onUnmappableCharacter(CodingErrorAction.REPORT);
        }
        return enc;
    }
}
