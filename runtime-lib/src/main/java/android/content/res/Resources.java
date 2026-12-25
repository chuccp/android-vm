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
        return dm;
    }

    public Configuration getConfiguration() {
        // 先从 VmContext 刷新窗口度量；只读 mDisplayMetrics 原始字段会拿到
        // 早于窗口创建的 0x0 值，orientation 永远被判成竖屏。
        DisplayMetrics dm = getDisplayMetrics();
        Configuration configuration = new Configuration(mConfiguration);
        configuration.density = dm.density > 0 ? dm.density : 2.0f;
        configuration.densityDpi = dm.densityDpi > 0 ? dm.densityDpi : 320;
        configuration.screenWidthDp = (int) (dm.widthPixels / configuration.density);
        configuration.screenHeightDp = (int) (dm.heightPixels / configuration.density);
        configuration.smallestScreenWidthDp = Math.min(
                configuration.screenWidthDp, configuration.screenHeightDp);
        configuration.orientation = dm.widthPixels > dm.heightPixels
                ? Configuration.ORIENTATION_LANDSCAPE
                : Configuration.ORIENTATION_PORTRAIT;
        // AOSP Configuration 公开字段面随窗口配置计算（宿主同口径）。此前
        // screenLayout/uiMode 等恒为 0，业务码按 screenLayout&SCREENLAYOUT_SIZE_MASK
        // 判定设备形态时全部走错分支，这里按 AOSP reduceScreenLayout 补齐。
        int hostScreenLayout = VmContext.hostScreenLayout();
        if (hostScreenLayout != 0) {
            configuration.screenLayout = hostScreenLayout;
        } else {
            int longDp = Math.max(configuration.screenWidthDp, configuration.screenHeightDp);
            int shortDp = Math.min(configuration.screenWidthDp, configuration.screenHeightDp);
            configuration.screenLayout = computeScreenLayout(longDp, shortDp);
        }
        int hostUiMode = VmContext.hostUiMode();
        configuration.uiMode = hostUiMode != 0
                ? hostUiMode : Configuration.UI_MODE_TYPE_NORMAL;
        int touchscreen = VmContext.hostTouchscreen();
        configuration.touchscreen = touchscreen != 0
                ? touchscreen : Configuration.TOUCHSCREEN_FINGER;
        int keyboard = VmContext.hostKeyboard();
        configuration.keyboard = keyboard != 0 ? keyboard : Configuration.KEYBOARD_NOKEYS;
        int keyboardHidden = VmContext.hostKeyboardHidden();
        configuration.keyboardHidden = keyboardHidden != 0
                ? keyboardHidden : Configuration.KEYBOARDHIDDEN_YES;
        int navigation = VmContext.hostNavigation();
        configuration.navigation = navigation != 0 ? navigation : Configuration.NAVIGATION_NONAV;
        int navigationHidden = VmContext.hostNavigationHidden();
        configuration.navigationHidden = navigationHidden != 0
                ? navigationHidden : Configuration.NAVIGATIONHIDDEN_YES;
        if (!sLoggedConfigDiag) {
            sLoggedConfigDiag = true;
            android.util.Log.i("NestVmConfigDiag", "screenLayout=0x"
                    + Integer.toHexString(configuration.screenLayout) + " uiMode=" + configuration.uiMode
                    + " dp=" + configuration.screenWidthDp + "x" + configuration.screenHeightDp
                    + " hostSL=0x" + Integer.toHexString(hostScreenLayout)
                    + " hostUI=" + hostUiMode + " touch=" + configuration.touchscreen);
        }
        return configuration;
    }

    private static boolean sLoggedConfigDiag;
    /** AOSP Configuration.reduceScreenLayout（long/short dp 口径）。 */
    private static int computeScreenLayout(int longDp, int shortDp) {
        int size;
        boolean longLayout;
        boolean compatNeeded;
        if (longDp < 470) {
            size = Configuration.SCREENLAYOUT_SIZE_SMALL;
            longLayout = false;
            compatNeeded = false;
        } else {
            if (longDp >= 960 && shortDp >= 720) {
                size = Configuration.SCREENLAYOUT_SIZE_XLARGE;
            } else if (longDp >= 640 && shortDp >= 480) {
                size = Configuration.SCREENLAYOUT_SIZE_LARGE;
            } else {
                size = Configuration.SCREENLAYOUT_SIZE_NORMAL;
            }
            compatNeeded = shortDp > 321 || longDp > 570;
            longLayout = ((longDp * 3) / 5) >= (shortDp - 1);
        }
        int layout = size;
        layout |= longLayout ? Configuration.SCREENLAYOUT_LONG_YES
                : Configuration.SCREENLAYOUT_LONG_NO;
        if (compatNeeded) layout |= Configuration.SCREENLAYOUT_COMPAT_NEEDED;
        return layout;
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
        try {
            int r = VmResources.getColor(this, id);
            android.util.Log.i("NestVmResDbg", "getColor(0x" + Integer.toHexString(id) + ")=" + Integer.toHexString(r) + " res=" + this);
            return r;
        } catch (Throwable t) {
            android.util.Log.i("NestVmResDbg", "getColor FAIL 0x" + Integer.toHexString(id) + " res=" + this, t);
            throw t;
        }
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
