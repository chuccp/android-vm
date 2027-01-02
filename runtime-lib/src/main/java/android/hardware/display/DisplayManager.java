package android.hardware.display;

/**
 * Guest 侧 android.hardware.display.DisplayManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class DisplayManager {

    public static final java.lang.String DISPLAY_CATEGORY_PRESENTATION = "android.hardware.display.category.PRESENTATION";
    public static final int MATCH_CONTENT_FRAMERATE_ALWAYS = 2;
    public static final int MATCH_CONTENT_FRAMERATE_NEVER = 0;
    public static final int MATCH_CONTENT_FRAMERATE_SEAMLESSS_ONLY = 1;
    public static final int MATCH_CONTENT_FRAMERATE_UNKNOWN = -1;
    public static final int VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR = 16;
    public static final int VIRTUAL_DISPLAY_FLAG_OWN_CONTENT_ONLY = 8;
    public static final int VIRTUAL_DISPLAY_FLAG_PRESENTATION = 2;
    public static final int VIRTUAL_DISPLAY_FLAG_PUBLIC = 1;
    public static final int VIRTUAL_DISPLAY_FLAG_SECURE = 4;

    public DisplayManager() {
    }

    private static android.view.Display defaultDisplay() {
        return new android.view.Display(android.content.VmContext.widthPixels(),
                android.content.VmContext.heightPixels());
    }

    public android.view.Display getDisplay(int displayId) {
        return displayId == android.view.Display.DEFAULT_DISPLAY ? defaultDisplay() : null;
    }

    public android.view.Display[] getDisplays() {
        return new android.view.Display[] { defaultDisplay() };
    }

    public android.view.Display[] getDisplays(java.lang.String category) {
        if (category == null || category.isEmpty()) {
            return getDisplays();
        }
        return new android.view.Display[0];
    }

    public void registerDisplayListener(android.hardware.display.DisplayManager.DisplayListener a0, android.os.Handler a1) {
    }

    public void unregisterDisplayListener(android.hardware.display.DisplayManager.DisplayListener a0) {
    }

    public android.hardware.display.VirtualDisplay createVirtualDisplay(java.lang.String a0, int a1, int a2, int a3, android.view.Surface a4, int a5) {
        return null;
    }

    public android.hardware.display.VirtualDisplay createVirtualDisplay(java.lang.String a0, int a1, int a2, int a3, android.view.Surface a4, int a5, android.hardware.display.VirtualDisplay.Callback a6, android.os.Handler a7) {
        return null;
    }

    public android.hardware.display.VirtualDisplay createVirtualDisplay(android.hardware.display.VirtualDisplayConfig a0) {
        return null;
    }

    public android.hardware.display.VirtualDisplay createVirtualDisplay(android.hardware.display.VirtualDisplayConfig a0, android.os.Handler a1, android.hardware.display.VirtualDisplay.Callback a2) {
        return null;
    }

    public android.hardware.display.HdrConversionMode getHdrConversionMode() {
        return null;
    }

    public int getMatchContentFrameRateUserPreference() {
        return 0;
    }

    public interface DisplayListener {

        default void onDisplayAdded(int a0) {
        }

        default void onDisplayRemoved(int a0) {
        }

        default void onDisplayChanged(int a0) {
        }
    }
}
