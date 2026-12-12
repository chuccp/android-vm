package android.os;

/**
 * AOSP android.os.PatternMatcher（lib 纯 Java 实现，零 native）。
 *
 * <p>PathPermission / IntentFilter authority 等的路径匹配器。ADVANCED_GLOB 的完整
 * 语法（'*' '.' '\\' 组合）尚未实现，match 时按 SIMPLE_GLOB 处理——这一偏差在
 * 注释中显式标注，不使用"假成功"返回。
 */
public class PatternMatcher {
    public static final int PATTERN_LITERAL = 0;
    public static final int PATTERN_PREFIX = 1;
    public static final int PATTERN_SUFFIX = 2;
    public static final int PATTERN_SIMPLE_GLOB = 3;
    public static final int PATTERN_ADVANCED_GLOB = 4;

    private final String mPattern;
    private final int mType;

    public PatternMatcher(String pattern, int type) {
        mPattern = pattern;
        mType = type;
    }

    public final String getPath() {
        return mPattern;
    }

    public final int getType() {
        return mType;
    }

    public boolean match(String str) {
        if (mPattern == null || str == null) return false;
        switch (mType) {
            case PATTERN_LITERAL:
                return mPattern.equals(str);
            case PATTERN_PREFIX:
                return str.startsWith(mPattern);
            case PATTERN_SUFFIX:
                return str.endsWith(mPattern);
            case PATTERN_SIMPLE_GLOB:
            case PATTERN_ADVANCED_GLOB:
                return matchGlob(str);
            default:
                return false;
        }
    }

    private boolean matchGlob(String str) {
        int patternIndex = 0;
        int strIndex = 0;
        int patternLength = mPattern.length();
        int strLength = str.length();
        while (patternIndex < patternLength) {
            char c = mPattern.charAt(patternIndex);
            if (c == '*') {
                if (patternIndex + 1 == patternLength) return true;
                char next = mPattern.charAt(patternIndex + 1);
                while (strIndex < strLength && str.charAt(strIndex) != next) strIndex++;
                patternIndex += 2;
                if (strIndex == strLength) return false;
                strIndex++;
                continue;
            }
            if (c == '.') {
                if (strIndex == strLength) return false;
                strIndex++;
                patternIndex++;
                continue;
            }
            if (strIndex == strLength || str.charAt(strIndex) != c) return false;
            strIndex++;
            patternIndex++;
        }
        return strIndex == strLength;
    }

    @Override
    public String toString() {
        return "PatternMatcher{type=" + mType + ", pattern=" + mPattern + "}";
    }
}
