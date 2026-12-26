package org.json;

/** Native scanning helpers for {@link JSONTokener} (VM intrinsic 脚手架). */
public final class VmJson {
    private VmJson() {
    }

    /** Returns (newPos << 32) | unsigned(c); c = -1 EOF, -2 unterminated comment. */
    public static long scanClean(String in, int pos) {
        throw new UnsupportedOperationException("VmJson.scanClean: VM intrinsic");
    }

    /**
     * Fast string scan: low word 0 = no escapes, 1 = valid escapes, 2 = fallback;
     * high word is pos after closing quote (0/1) or input length (2).
     */
    public static long scanString(String in, int pos, int quote) {
        throw new UnsupportedOperationException("VmJson.scanString: VM intrinsic");
    }

    /** Unescape a validated JSON string slice [start, end). */
    public static String unescapeString(String in, int start, int end) {
        throw new UnsupportedOperationException("VmJson.unescapeString: VM intrinsic");
    }

    /** Index of first \r/\n/char in excluded starting at pos. */
    public static int scanTo(String in, int pos, String excluded) {
        throw new UnsupportedOperationException("VmJson.scanTo: VM intrinsic");
    }
}
