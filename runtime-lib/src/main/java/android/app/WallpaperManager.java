package android.app;

/**
 * Guest 侧 android.app.WallpaperManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WallpaperManager {

    public static final java.lang.String ACTION_CHANGE_LIVE_WALLPAPER = "android.service.wallpaper.CHANGE_LIVE_WALLPAPER";
    public static final java.lang.String ACTION_CROP_AND_SET_WALLPAPER = "android.service.wallpaper.CROP_AND_SET_WALLPAPER";
    public static final java.lang.String ACTION_LIVE_WALLPAPER_CHOOSER = "android.service.wallpaper.LIVE_WALLPAPER_CHOOSER";
    public static final java.lang.String COMMAND_DROP = "android.home.drop";
    public static final java.lang.String COMMAND_SECONDARY_TAP = "android.wallpaper.secondaryTap";
    public static final java.lang.String COMMAND_TAP = "android.wallpaper.tap";
    public static final java.lang.String EXTRA_LIVE_WALLPAPER_COMPONENT = "android.service.wallpaper.extra.LIVE_WALLPAPER_COMPONENT";
    public static final int FLAG_LOCK = 2;
    public static final int FLAG_SYSTEM = 1;
    public static final java.lang.String WALLPAPER_PREVIEW_META_DATA = "android.wallpaper.preview";

    public WallpaperManager() {
    }

    public static android.app.WallpaperManager getInstance(android.content.Context a0) {
        return null;
    }

    public android.graphics.drawable.Drawable getDrawable() {
        return null;
    }

    public android.graphics.drawable.Drawable getDrawable(int a0) {
        return null;
    }

    public android.graphics.drawable.Drawable getBuiltInDrawable() {
        return null;
    }

    public android.graphics.drawable.Drawable getBuiltInDrawable(int a0) {
        return null;
    }

    public android.graphics.drawable.Drawable getBuiltInDrawable(int a0, int a1, boolean a2, float a3, float a4) {
        return null;
    }

    public android.graphics.drawable.Drawable getBuiltInDrawable(int a0, int a1, boolean a2, float a3, float a4, int a5) {
        return null;
    }

    public android.graphics.drawable.Drawable peekDrawable() {
        return null;
    }

    public android.graphics.drawable.Drawable peekDrawable(int a0) {
        return null;
    }

    public android.graphics.drawable.Drawable getFastDrawable() {
        return null;
    }

    public android.graphics.drawable.Drawable getFastDrawable(int a0) {
        return null;
    }

    public android.graphics.drawable.Drawable peekFastDrawable() {
        return null;
    }

    public android.graphics.drawable.Drawable peekFastDrawable(int a0) {
        return null;
    }

    public android.os.ParcelFileDescriptor getWallpaperFile(int a0) {
        return null;
    }

    public void addOnColorsChangedListener(android.app.WallpaperManager.OnColorsChangedListener a0, android.os.Handler a1) {
    }

    public void removeOnColorsChangedListener(android.app.WallpaperManager.OnColorsChangedListener a0) {
    }

    public android.app.WallpaperColors getWallpaperColors(int a0) {
        return null;
    }

    public void forgetLoadedWallpaper() {
    }

    public android.app.WallpaperInfo getWallpaperInfo() {
        return null;
    }

    public android.app.WallpaperInfo getWallpaperInfo(int a0) {
        return null;
    }

    public int getWallpaperId(int a0) {
        return 0;
    }

    public android.content.Intent getCropAndSetWallpaperIntent(android.net.Uri a0) {
        return null;
    }

    public void setResource(int a0) {
    }

    public int setResource(int a0, int a1) {
        return 0;
    }

    public void setBitmap(android.graphics.Bitmap a0) {
    }

    public int setBitmap(android.graphics.Bitmap a0, android.graphics.Rect a1, boolean a2) {
        return 0;
    }

    public int setBitmap(android.graphics.Bitmap a0, android.graphics.Rect a1, boolean a2, int a3) {
        return 0;
    }

    public void setStream(java.io.InputStream a0) {
    }

    public int setStream(java.io.InputStream a0, android.graphics.Rect a1, boolean a2) {
        return 0;
    }

    public int setStream(java.io.InputStream a0, android.graphics.Rect a1, boolean a2, int a3) {
        return 0;
    }

    public boolean hasResourceWallpaper(int a0) {
        return false;
    }

    public int getDesiredMinimumWidth() {
        return 0;
    }

    public int getDesiredMinimumHeight() {
        return 0;
    }

    public void suggestDesiredDimensions(int a0, int a1) {
    }

    public void setDisplayPadding(android.graphics.Rect a0) {
    }

    public void clearWallpaper() {
    }

    public void setWallpaperOffsets(android.os.IBinder a0, float a1, float a2) {
    }

    public void setWallpaperOffsetSteps(float a0, float a1) {
    }

    public void sendWallpaperCommand(android.os.IBinder a0, java.lang.String a1, int a2, int a3, int a4, android.os.Bundle a5) {
    }

    public boolean isWallpaperSupported() {
        return false;
    }

    public boolean isSetWallpaperAllowed() {
        return false;
    }

    public void clearWallpaperOffsets(android.os.IBinder a0) {
    }

    public void clear() {
    }

    public void clear(int a0) {
    }

    public interface OnColorsChangedListener {

        default void onColorsChanged(android.app.WallpaperColors a0, int a1) {
        }
    }
}
