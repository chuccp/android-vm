package java.util;

/**
 * Minimal StringTokenizer. androidx.multidex uses it to parse the VM version,
 * so the constructor and token iteration must match the JDK contract.
 */
public class StringTokenizer implements Enumeration<Object> {
    private String mValue;
    private int mPosition;
    private int mMaxPosition;
    private String mDelimiters;
    private boolean mReturnDelims;

    public StringTokenizer(String value, String delimiters, boolean returnDelims) {
        mValue = value == null ? "" : value;
        mDelimiters = delimiters == null ? "" : delimiters;
        mReturnDelims = returnDelims;
        mPosition = 0;
        mMaxPosition = mValue.length();
    }

    public StringTokenizer(String value, String delimiters) {
        this(value, delimiters, false);
    }

    public StringTokenizer(String value) {
        this(value, " \t\n\r\f", false);
    }

    private boolean isDelimiter(char c) {
        return mDelimiters.indexOf(c) >= 0;
    }

    public boolean hasMoreTokens() {
        return scanTokenStart() < mMaxPosition;
    }

    private int scanTokenStart() {
        int position = mPosition;
        while (position < mMaxPosition) {
            char c = mValue.charAt(position);
            if (!isDelimiter(c)) break;
            if (mReturnDelims) return position;
            position++;
        }
        return position;
    }

    public String nextToken() {
        int start = scanTokenStart();
        if (start >= mMaxPosition) throw new NoSuchElementException();
        char first = mValue.charAt(start);
        if (mReturnDelims && isDelimiter(first)) {
            mPosition = start + 1;
            return mValue.substring(start, start + 1);
        }
        int end = start;
        while (end < mMaxPosition && !isDelimiter(mValue.charAt(end))) end++;
        mPosition = end;
        return mValue.substring(start, end);
    }

    public String nextToken(String delimiters) {
        mDelimiters = delimiters == null ? "" : delimiters;
        return nextToken();
    }

    public int countTokens() {
        int count = 0;
        int position = mPosition;
        while (position < mMaxPosition) {
            char c = mValue.charAt(position);
            if (isDelimiter(c)) {
                if (mReturnDelims) count++;
                position++;
                continue;
            }
            while (position < mMaxPosition && !isDelimiter(mValue.charAt(position))) {
                position++;
            }
            count++;
        }
        return count;
    }

    @Override
    public boolean hasMoreElements() {
        return hasMoreTokens();
    }

    @Override
    public Object nextElement() {
        return nextToken();
    }
}
