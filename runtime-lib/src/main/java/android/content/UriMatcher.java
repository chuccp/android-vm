package android.content;

import android.net.Uri;
import java.util.ArrayList;
import java.util.List;

/** Android framework UriMatcher (AOSP-compatible addURI/match semantics). */
public class UriMatcher {
    public static final int NO_MATCH = -1;

    private final int mCode;
    private final List<Entry> mEntries = new ArrayList<>();

    public UriMatcher(int code) {
        mCode = code;
    }

    public void addURI(String authority, String path, int code) {
        if (authority == null) throw new IllegalArgumentException("authority null");
        // Android UriMatcher accepts paths with or without a leading '/'
        // (e.g. addURI(AUTHORITY, "account/#", CODE)); normalize for match().
        String normalized = path == null ? "" : path;
        if (!normalized.isEmpty() && normalized.charAt(0) != '/') {
            normalized = "/" + normalized;
        }
        mEntries.add(new Entry(authority, normalized, code));
    }

    public int match(Uri uri) {
        if (uri == null) return NO_MATCH;
        String authority = uri.getAuthority();
        String path = uri.getPath();
        if (path == null) path = "";
        for (int i = 0; i < mEntries.size(); i++) {
            Entry e = mEntries.get(i);
            if (!e.authority.equals(authority)) continue;
            if (matchesPath(e.pathPattern, path)) return e.code;
        }
        if (authority != null) {
            for (int i = 0; i < mEntries.size(); i++) {
                Entry e = mEntries.get(i);
                if (!e.authorityWildcard && !e.authority.equals(authority)) continue;
                if (e.authorityWildcard && !matchesAuthorityWildcard(e.authority, authority)) continue;
                if (matchesPath(e.pathPattern, path)) return e.code;
            }
        }
        return NO_MATCH;
    }

    private static boolean matchesAuthorityWildcard(String pattern, String authority) {
        if (pattern.equals("*")) return true;
        if (pattern.endsWith(".*")) {
            String prefix = pattern.substring(0, pattern.length() - 1);
            return authority.startsWith(prefix);
        }
        return pattern.equals(authority);
    }

    /**
     * Direct path-pattern matcher replacing the old RE2J regex compiled for each
     * addURI entry. Semantics match the prior translation exactly:
     *   '*' -> [^/]* (any run inside one path segment)
     *   '#' -> [0-9]+ (one or more ASCII digits inside one path segment)
     *   empty path -> matches "" and "/"
     *   all other characters are literals; the whole path must match.
     * UriMatcher is on the hot path of ContentProvider queries (SharedPreferences
     * providers query once per key), so avoiding regex interpretation is a large
     * general win for all apps.
     */
    static boolean matchesPath(String pattern, String path) {
        if (pattern.isEmpty()) return path.isEmpty() || path.equals("/");
        final int plen = pattern.length();
        final int slen = path.length();
        int p = 0;
        int s = 0;
        while (true) {
            int pe = pattern.indexOf('/', p);
            if (pe < 0) pe = plen;
            int se = path.indexOf('/', s);
            if (se < 0) se = slen;
            if (!matchSegment(pattern, p, pe, path, s, se)) return false;
            if (pe == plen || se == slen) return pe == plen && se == slen;
            p = pe + 1;
            s = se + 1;
        }
    }

    private static boolean matchSegment(String pat, int p, int pe, String s, int si, int se) {
        while (p < pe) {
            char c = pat.charAt(p);
            if (c == '*') {
                while (p < pe && pat.charAt(p) == '*') p++;
                if (p == pe) return true;
                for (int k = si; k <= se; k++) {
                    if (matchSegment(pat, p, pe, s, k, se)) return true;
                }
                return false;
            }
            if (c == '#') {
                if (si >= se) return false;
                char first = s.charAt(si);
                if (first < '0' || first > '9') return false;
                int k = si + 1;
                while (k < se) {
                    char d = s.charAt(k);
                    if (d < '0' || d > '9') break;
                    k++;
                }
                for (int e = k; e > si; e--) {
                    if (matchSegment(pat, p + 1, pe, s, e, se)) return true;
                }
                return false;
            }
            if (si >= se || c != s.charAt(si)) return false;
            p++;
            si++;
        }
        return si == se;
    }

    private static final class Entry {
        final String authority;
        final boolean authorityWildcard;
        final String pathPattern;
        final int code;

        Entry(String authority, String pathPattern, int code) {
            this.authority = authority;
            this.authorityWildcard = authority.equals("*") || authority.endsWith(".*");
            this.pathPattern = pathPattern;
            this.code = code;
        }
    }
}
