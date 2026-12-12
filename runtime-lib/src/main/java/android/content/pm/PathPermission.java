package android.content.pm;

import android.os.PatternMatcher;

/**
 * AOSP android.content.pm.PathPermission：ProviderInfo 里 <path-permission> 的投影。
 */
public class PathPermission extends PatternMatcher {
    private final String mReadPermission;
    private final String mWritePermission;

    public PathPermission(String pattern, int type, String readPermission,
                          String writePermission) {
        super(pattern, type);
        mReadPermission = readPermission;
        mWritePermission = writePermission;
    }

    public PathPermission(String pattern, String readPermission, String writePermission) {
        this(pattern, PATTERN_LITERAL, readPermission, writePermission);
    }

    public String getReadPermission() {
        return mReadPermission;
    }

    public String getWritePermission() {
        return mWritePermission;
    }
}
