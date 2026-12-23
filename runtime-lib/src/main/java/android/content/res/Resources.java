package android.content.res;

import android.content.VmContext;
import android.util.DisplayMetrics;
import android.graphics.drawable.Drawable;
import android.util.TypedValue;
import android.os.ParcelFileDescriptor;
import java.io.IOException;
import java.io.InputStream;

/** Guest resource surface with host-independent defaults. */
public class Resources {
    /** AOSP Resources.NotFoundException。 */
    public static class NotFoundException extends RuntimeException {
        public NotFoundException() {
        }

        public NotFoundException(String name) {
            super(name);
        }

        public NotFoundException(String name, Exception cause) {
            super(name, cause);
        }
    }

    // Field offsets 0/8 are populated by the native resource seam with the
    // active APK path and package name. Keep these first in the object layout.
    private String mApkPath;
    private String mPackageName;
    private DisplayMetrics mDisplayMetrics = new DisplayMetrics();
    private Configuration mConfiguration = new Configuration();

    public Resources() {
    }

    public Resources(android.content.res.AssetManager assets, DisplayMetrics metrics,
                     Configuration config) {
        if (metrics != null) mDisplayMetrics = metrics;
        if (config != null) mConfiguration = config;
    }

    public Resources(ClassLoader classLoader) {
    }

    private static boolean sLoggedMetrics;

    public DisplayMetrics getDisplayMetrics() {
        // AOSP：Resources 的 DisplayMetrics 由 ResourcesManager 随窗口/配置
        // 持续同步。这里由 VmContext（guest 窗口 + 宿主 display 密度）提供
        // 唯一来源，每次取值都刷新，避免早期读到回退 720x1280 后被永久缓存。
        DisplayMetrics dm = mDisplayMetrics;
        dm.density = VmContext.density();
        dm.scaledDensity = VmContext.scaledDensity();
        dm.densityDpi = VmContext.densityDpi();
        dm.xdpi = VmContext.xdpi();
        dm.ydpi = VmContext.ydpi();
        dm.widthPixels = VmContext.widthPixels();
        dm.heightPixels = VmContext.heightPixels();
        if (!sLoggedMetrics) {
            sLoggedMetrics = true;
            android.util.Log.d("NestVmRes", "displayMetrics=" + dm);
        }
        return dm;
    }

    public Configuration getConfiguration() {
        Configuration configuration = new Configuration(mConfiguration);
        configuration.density = mDisplayMetrics.density > 0
                ? mDisplayMetrics.density : 2.0f;
        configuration.densityDpi = mDisplayMetrics.densityDpi > 0
                ? mDisplayMetrics.densityDpi : 320;
        configuration.screenWidthDp =
                (int) (mDisplayMetrics.widthPixels / configuration.density);
        configuration.screenHeightDp =
                (int) (mDisplayMetrics.heightPixels / configuration.density);
        configuration.smallestScreenWidthDp = Math.min(
                configuration.screenWidthDp, configuration.screenHeightDp);
        configuration.orientation = mDisplayMetrics.widthPixels
                > mDisplayMetrics.heightPixels
                ? Configuration.ORIENTATION_LANDSCAPE
                : Configuration.ORIENTATION_PORTRAIT;
        return configuration;
    }

    public Drawable getDrawable(int id) {
        return null;
    }

    public Drawable getDrawable(int id, Theme theme) {
        return getDrawable(id);
    }

    public InputStream openRawResource(int id) {
        return null;
    }

    public InputStream openRawResource(int id, TypedValue value) {
        return openRawResource(id);
    }

    public AssetFileDescriptor openRawResourceFd(int id) throws NotFoundException {
        long[] info = VmResources.openRawFd(this, id);
        if (info == null || info.length < 3) {
            throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id));
        }
        try {
            ParcelFileDescriptor pfd = ParcelFileDescriptor.fromFd((int) info[0]);
            return new AssetFileDescriptor(pfd, info[1], info[2]);
        } catch (IOException e) {
            NotFoundException nf =
                    new NotFoundException("Resource ID #0x" + Integer.toHexString(id));
            nf.initCause(e);
            throw nf;
        }
    }

    public AssetFileDescriptor openRawResourceFd(int id, TypedValue value)
            throws NotFoundException {
        return openRawResourceFd(id);
    }

    public float getDimension(int id) {
        return VmResources.getDimension(this, id);
    }

    public int getDimensionPixelOffset(int id) {
        return VmResources.getDimensionPixelOffset(this, id);
    }

    public int getDimensionPixelSize(int id) {
        return VmResources.getDimensionPixelSize(this, id);
    }

    public int getColor(int id) {
        return VmResources.getColor(this, id);
    }

    public int getInteger(int id) {
        return VmResources.getInteger(this, id);
    }

    public boolean getBoolean(int id) {
        return VmResources.getBoolean(this, id);
    }

    public CharSequence getText(int id) {
        return getString(id);
    }

    public String getString(int id) {
        return VmResources.getString(this, id);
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
        if (configuration != null) {
            Configuration merged = new Configuration(mConfiguration);
            merged.updateFrom(configuration);
            mConfiguration = merged;
        }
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
