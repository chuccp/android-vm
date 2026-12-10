package android.content.res;

import android.util.DisplayMetrics;

/** Guest resource surface with host-independent defaults. */
public class Resources {
    private final DisplayMetrics mDisplayMetrics = new DisplayMetrics();

    public Resources() {
    }

    public DisplayMetrics getDisplayMetrics() {
        return mDisplayMetrics;
    }

    public Configuration getConfiguration() {
        return new Configuration();
    }

    public float getDimension(int id) {
        return 0f;
    }

    public int getDimensionPixelOffset(int id) {
        return 0;
    }

    public int getDimensionPixelSize(int id) {
        return 0;
    }

    public int getColor(int id) {
        return 0;
    }

    public int getInteger(int id) {
        return 0;
    }

    public boolean getBoolean(int id) {
        return false;
    }

    public CharSequence getText(int id) {
        return "";
    }

    public String getString(int id) {
        return "";
    }

    public CharSequence[] getTextArray(int id) {
        return new CharSequence[0];
    }

    public String[] getStringArray(int id) {
        return new String[0];
    }

    public int getIdentifier(String name, String defType, String defPackage) {
        return 0;
    }

    public String getResourceName(int id) {
        return "";
    }

    public String getResourceEntryName(int id) {
        return "";
    }

    public String getResourcePackageName(int id) {
        return "";
    }

    public String getResourceTypeName(int id) {
        return "";
    }

    public void updateConfiguration(Configuration configuration,
                                    DisplayMetrics metrics) {
        if (metrics != null) mDisplayMetrics.setTo(metrics);
    }

    public static Resources getSystem() {
        return new Resources();
    }

    public static class Theme {
        public TypedArray obtainStyledAttributes(int[] attrs) {
            return new TypedArray(null, new int[0], new int[0], 0);
        }

        public TypedArray obtainStyledAttributes(int resId, int[] attrs) {
            return obtainStyledAttributes(attrs);
        }
    }
}
