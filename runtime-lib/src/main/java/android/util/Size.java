package android.util;

public final class Size {
    private final int mWidth;
    private final int mHeight;

    public Size(int width, int height) {
        mWidth = width;
        mHeight = height;
    }

    public int getWidth() { return mWidth; }
    public int getHeight() { return mHeight; }

    @Override
    public boolean equals(Object obj) {
        if (obj == null) return false;
        if (this == obj) return true;
        if (obj instanceof Size) {
            Size other = (Size) obj;
            return mWidth == other.mWidth && mHeight == other.mHeight;
        }
        return false;
    }

    @Override
    public int hashCode() { return mWidth * 31 + mHeight; }

    @Override
    public String toString() { return mWidth + "x" + mHeight; }

    public static Size parseSize(String string) throws NumberFormatException {
        if (string == null) throw new IllegalArgumentException("string must not be null");
        int sep = string.indexOf('x');
        if (sep < 0) sep = string.indexOf('*');
        if (sep < 0) throw new NumberFormatException("Invalid Size: " + string);
        int w = Integer.parseInt(string.substring(0, sep).trim());
        int h = Integer.parseInt(string.substring(sep + 1).trim());
        if (w < 0 || h < 0) throw new IllegalArgumentException("Negative dimension");
        return new Size(w, h);
    }
}
