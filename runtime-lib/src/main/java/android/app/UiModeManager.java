package android.app;

/** Minimal AOSP android.app.UiModeManager projection. */
public class UiModeManager {
    public static final int MODE_NIGHT_AUTO = 0;
    public static final int MODE_NIGHT_NO = 1;
    public static final int MODE_NIGHT_YES = 2;
    public static final int MODE_NIGHT_CUSTOM = 3;
    public static final int MODE_NIGHT_AUTO_BATTERY = 4;

    public static final int CONTEXT_UI_MODE_TYPE_NORMAL = 0;
    public static final int CONTEXT_UI_MODE_TYPE_DESK = 2;
    public static final int CONTEXT_UI_MODE_TYPE_CAR = 3;
    public static final int CONTEXT_UI_MODE_TYPE_TELEVISION = 4;
    public static final int CONTEXT_UI_MODE_TYPE_APPLIANCE = 5;
    public static final int CONTEXT_UI_MODE_TYPE_WATCH = 6;
    public static final int CONTEXT_UI_MODE_TYPE_VR_HEADSET = 7;

    private int mNightMode = MODE_NIGHT_NO;

    public UiModeManager() {
    }

    public int getNightMode() { return mNightMode; }
    public void setNightMode(int mode) { mNightMode = mode; }
    public int getCurrentModeType() { return CONTEXT_UI_MODE_TYPE_NORMAL; }
    public boolean isNightModeEnabled() { return mNightMode == MODE_NIGHT_YES; }
    public void setApplicationNightMode(int mode) { mNightMode = mode; }
    public boolean setNightModeActivated(boolean active) {
        mNightMode = active ? MODE_NIGHT_YES : MODE_NIGHT_NO;
        return true;
    }
}
