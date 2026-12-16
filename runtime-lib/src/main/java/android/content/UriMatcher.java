package android.content;

import android.net.Uri;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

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
            if (e.pattern.matcher(path).matches()) return e.code;
        }
        if (authority != null) {
            for (int i = 0; i < mEntries.size(); i++) {
                Entry e = mEntries.get(i);
                if (!e.authorityWildcard && !e.authority.equals(authority)) continue;
                if (e.authorityWildcard && !matchesAuthorityWildcard(e.authority, authority)) continue;
                if (e.pattern.matcher(path).matches()) return e.code;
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

    private static final class Entry {
        final String authority;
        final boolean authorityWildcard;
        final Pattern pattern;
        final int code;

        Entry(String authority, String path, int code) {
            this.authority = authority;
            this.authorityWildcard = authority.equals("*") || authority.endsWith(".*");
            this.pattern = compilePath(path);
            this.code = code;
        }

        private static Pattern compilePath(String path) {
            if (path.isEmpty()) return Pattern.compile("/?");
            StringBuilder regex = new StringBuilder();
            for (int i = 0; i < path.length(); i++) {
                char c = path.charAt(i);
                if (c == '*') {
                    regex.append("[^/]*");
                } else if (c == '#') {
                    regex.append("[0-9]+");
                } else {
                    if ("\\.^$|?+()[]{}".indexOf(c) >= 0) regex.append('\\');
                    regex.append(c);
                }
            }
            return Pattern.compile(regex.toString());
        }
    }
}