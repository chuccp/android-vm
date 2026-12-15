package java.nio.charset;

/**
 * Guest Charset. The VM's String encode/decode paths only need the canonical
 * name; Okio and the network stack use Charset as a token and pass it through
 * String.getBytes(Charset) / String(byte[], Charset).
 */
public class Charset implements Comparable<Charset> {
    private final String name;

    protected Charset(String canonicalName, String[] aliases) {
        this.name = canonicalName;
    }

    private Charset(String canonicalName) {
        this.name = canonicalName;
    }

    public static Charset defaultCharset() {
        return StandardCharsets.UTF_8;
    }

    public static Charset forName(String charsetName) {
        if (charsetName == null) throw new IllegalArgumentException("charsetName == null");
        String normalized = normalize(charsetName);
        if (normalized.equals("UTF8") || normalized.equals("UNICODE11UTF8")) {
            return StandardCharsets.UTF_8;
        }
        if (normalized.equals("USASCII") || normalized.equals("ASCII")
                || normalized.equals("ISO646US")) {
            return StandardCharsets.US_ASCII;
        }
        if (normalized.equals("ISO88591") || normalized.equals("LATIN1")
                || normalized.equals("L1")) {
            return StandardCharsets.ISO_8859_1;
        }
        if (normalized.equals("UTF16")) return StandardCharsets.UTF_16;
        if (normalized.equals("UTF16BE")) return StandardCharsets.UTF_16BE;
        if (normalized.equals("UTF16LE")) return StandardCharsets.UTF_16LE;
        if (normalized.equals("UTF32BE")) return new Charset("UTF-32BE");
        if (normalized.equals("UTF32LE")) return new Charset("UTF-32LE");
        if (normalized.equals("UTF32")) return new Charset("UTF-32");
        throw new UnsupportedCharsetException(charsetName);
    }

    public static boolean isSupported(String charsetName) {
        try {
            forName(charsetName);
            return true;
        } catch (IllegalArgumentException e) {
            return false;
        }
    }

    private static String normalize(String value) {
        StringBuilder builder = new StringBuilder(value.length());
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (c == '-' || c == '_' || c == '.' || c == ' ') continue;
            if (c >= 'a' && c <= 'z') c = (char) (c - 32);
            builder.append(c);
        }
        return builder.toString();
    }

    public final String name() {
        return name;
    }

    public String displayName() {
        return name;
    }

    @Override
    public String toString() {
        return name;
    }

    @Override
    public final boolean equals(Object other) {
        return this == other
                || (other instanceof Charset && name.equals(((Charset) other).name));
    }

    @Override
    public final int hashCode() {
        return name.hashCode();
    }

    @Override
    public final int compareTo(Charset other) {
        return name.compareTo(other.name);
    }

    public boolean contains(Charset cs) {
        return this == cs;
    }
}
