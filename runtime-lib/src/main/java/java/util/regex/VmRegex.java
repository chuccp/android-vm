package java.util.regex;

/** Native host regex bridge for {@link Matcher}. */
public final class VmRegex {
    private VmRegex() {
    }

    /**
     * Returns Object[4]:
     *   [0] String[] groups (null when not matched)
     *   [1] int[] starts (absolute input offsets, -1 for unmatched group)
     *   [2] int[] ends
     *   [3] int[] meta; meta[0] = groupCount
     * Returns null when the host bridge is unavailable (caller falls back to RE2J).
     * mode: 0 = matches(regionStart,regionEnd),
     *       1 = lookingAt(regionStart,regionEnd),
     *       2 = find(full input, search from arg0; arg1 must be input.length()).
     */
    public static Object[] match(String pattern, int flags, String input, int mode,
                                 int regionStart, int regionEnd) {
        throw new UnsupportedOperationException("VmRegex.match: VM intrinsic");
    }

    /** Host Matcher.replaceFirst/replaceAll; null means fallback to RE2J. */
    public static String replace(String pattern, int flags, String input,
                                 String replacement, boolean all) {
        throw new UnsupportedOperationException("VmRegex.replace: VM intrinsic");
    }
}
