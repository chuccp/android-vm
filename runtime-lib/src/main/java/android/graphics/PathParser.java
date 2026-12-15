package android.graphics;

/**
 * Minimal SVG path-data parser covering the commands used by Android's
 * animation and vector APIs. Arcs are flattened into line segments.
 */
public final class PathParser {
    private final String mData;
    private int mIndex;
    private Path mPath;
    private float mLastX;
    private float mLastY;
    private float mStartX;
    private float mStartY;
    private float mLastControlX;
    private float mLastControlY;
    private char mPreviousCommand;

    private PathParser(String data) {
        mData = data == null ? "" : data;
    }

    public static Path createPathFromPathData(String pathData) {
        PathParser parser = new PathParser(pathData);
        return parser.parse();
    }

    private Path parse() {
        mPath = new Path();
        char command = 0;
        while (true) {
            skipSeparators();
            if (mIndex >= mData.length()) break;
            char c = mData.charAt(mIndex);
            if (isCommand(c)) {
                command = c;
                mIndex++;
            } else if (command == 0) {
                break;
            } else if (command == 'M') {
                command = 'L';
            } else if (command == 'm') {
                command = 'l';
            }
            boolean relative = command >= 'a' && command <= 'z';
            char upper = relative ? (char) (command - 32) : command;
            if (upper == 'Z') {
                mPath.close();
                mLastX = mStartX;
                mLastY = mStartY;
                mPreviousCommand = 'Z';
                continue;
            }
            if (upper == 'M') {
                float x = readNumber();
                float y = readNumber();
                if (relative) {
                    x += mLastX;
                    y += mLastY;
                }
                mPath.moveTo(x, y);
                mLastX = mStartX = x;
                mLastY = mStartY = y;
                mPreviousCommand = 'M';
            } else if (upper == 'L') {
                float x = readNumber();
                float y = readNumber();
                if (relative) {
                    x += mLastX;
                    y += mLastY;
                }
                mPath.lineTo(x, y);
                mLastX = x;
                mLastY = y;
                mPreviousCommand = 'L';
            } else if (upper == 'H') {
                float x = readNumber();
                if (relative) x += mLastX;
                mPath.lineTo(x, mLastY);
                mLastX = x;
                mPreviousCommand = 'H';
            } else if (upper == 'V') {
                float y = readNumber();
                if (relative) y += mLastY;
                mPath.lineTo(mLastX, y);
                mLastY = y;
                mPreviousCommand = 'V';
            } else if (upper == 'C') {
                float c1x = readNumber();
                float c1y = readNumber();
                float c2x = readNumber();
                float c2y = readNumber();
                float x = readNumber();
                float y = readNumber();
                if (relative) {
                    c1x += mLastX; c1y += mLastY;
                    c2x += mLastX; c2y += mLastY;
                    x += mLastX; y += mLastY;
                }
                mPath.cubicTo(c1x, c1y, c2x, c2y, x, y);
                mLastControlX = c2x;
                mLastControlY = c2y;
                mLastX = x;
                mLastY = y;
                mPreviousCommand = 'C';
            } else if (upper == 'S') {
                float c2x = readNumber();
                float c2y = readNumber();
                float x = readNumber();
                float y = readNumber();
                if (relative) {
                    c2x += mLastX; c2y += mLastY;
                    x += mLastX; y += mLastY;
                }
                float c1x = mLastX;
                float c1y = mLastY;
                if (mPreviousCommand == 'C' || mPreviousCommand == 'S') {
                    c1x = 2f * mLastX - mLastControlX;
                    c1y = 2f * mLastY - mLastControlY;
                }
                mPath.cubicTo(c1x, c1y, c2x, c2y, x, y);
                mLastControlX = c2x;
                mLastControlY = c2y;
                mLastX = x;
                mLastY = y;
                mPreviousCommand = 'S';
            } else if (upper == 'Q') {
                float cx = readNumber();
                float cy = readNumber();
                float x = readNumber();
                float y = readNumber();
                if (relative) {
                    cx += mLastX; cy += mLastY;
                    x += mLastX; y += mLastY;
                }
                mPath.quadTo(cx, cy, x, y);
                mLastControlX = cx;
                mLastControlY = cy;
                mLastX = x;
                mLastY = y;
                mPreviousCommand = 'Q';
            } else if (upper == 'T') {
                float x = readNumber();
                float y = readNumber();
                if (relative) {
                    x += mLastX; y += mLastY;
                }
                float cx = mLastX;
                float cy = mLastY;
                if (mPreviousCommand == 'Q' || mPreviousCommand == 'T') {
                    cx = 2f * mLastX - mLastControlX;
                    cy = 2f * mLastY - mLastControlY;
                }
                mPath.quadTo(cx, cy, x, y);
                mLastControlX = cx;
                mLastControlY = cy;
                mLastX = x;
                mLastY = y;
                mPreviousCommand = 'T';
            } else if (upper == 'A') {
                readNumber(); // rx
                readNumber(); // ry
                readNumber(); // x-axis rotation
                readFlag();   // large-arc
                readFlag();   // sweep
                float x = readNumber();
                float y = readNumber();
                if (relative) {
                    x += mLastX;
                    y += mLastY;
                }
                mPath.lineTo(x, y);
                mLastX = x;
                mLastY = y;
                mPreviousCommand = 'A';
            } else {
                break;
            }
        }
        return mPath;
    }

    private static boolean isCommand(char c) {
        return "MmLlHhVvCcSsQqTtAaZz".indexOf(c) >= 0;
    }

    private void skipSeparators() {
        while (mIndex < mData.length()) {
            char c = mData.charAt(mIndex);
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ',') {
                mIndex++;
            } else {
                break;
            }
        }
    }

    private float readNumber() {
        skipSeparators();
        int start = mIndex;
        if (mIndex < mData.length()) {
            char c = mData.charAt(mIndex);
            if (c == '+' || c == '-') mIndex++;
        }
        boolean dot = false;
        while (mIndex < mData.length()) {
            char c = mData.charAt(mIndex);
            if (c >= '0' && c <= '9') {
                mIndex++;
            } else if (c == '.' && !dot) {
                dot = true;
                mIndex++;
            } else if (c == 'e' || c == 'E') {
                mIndex++;
                if (mIndex < mData.length()
                        && (mData.charAt(mIndex) == '+' || mData.charAt(mIndex) == '-')) {
                    mIndex++;
                }
            } else {
                break;
            }
        }
        if (mIndex == start) return 0f;
        try {
            return Float.parseFloat(mData.substring(start, mIndex));
        } catch (Throwable ignored) {
            return 0f;
        }
    }

    private void readFlag() {
        skipSeparators();
        if (mIndex < mData.length()) {
            char c = mData.charAt(mIndex);
            if (c == '0' || c == '1') mIndex++;
        }
    }
}
