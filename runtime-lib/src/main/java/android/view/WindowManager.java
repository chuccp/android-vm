package android.view;

import android.os.IBinder;

/** Android WindowManager surface backed by the VM single-window bridge. */
public interface WindowManager extends ViewManager {
    default int addScreenRecordingCallback(java.util.concurrent.Executor executor,
            java.util.function.Consumer<Integer> callback) {
        return 0;
    }

    default void removeScreenRecordingCallback(java.util.function.Consumer<Integer> callback) {
    }

    default boolean hasWindowExtensionsEnabled() {
        return false;
    }
    Display getDefaultDisplay();

    void removeViewImmediate(View view);

    /** AOSP API 30 公开面：当前窗口的度量信息。 */
    default WindowMetrics getCurrentWindowMetrics() {
        Display d = getDefaultDisplay();
        int w = d != null ? d.getWidth() : 0;
        int h = d != null ? d.getHeight() : 0;
        return new WindowMetrics(new android.graphics.Rect(0, 0, w, h),
                new WindowInsets(), d != null ? d.getResourcesDensity() : 1.0f);
    }

    default WindowMetrics getMaximumWindowMetrics() {
        return getCurrentWindowMetrics();
    }

    class LayoutParams extends ViewGroup.LayoutParams {
        public CharSequence title;

        public static final int FIRST_APPLICATION_WINDOW = 1;
        public static final int LAST_APPLICATION_WINDOW = 99;
        public static final int FIRST_SUB_WINDOW = 1000;
        public static final int LAST_SUB_WINDOW = 1999;
        public static final int FIRST_SYSTEM_WINDOW = 2000;
        public static final int LAST_SYSTEM_WINDOW = 2999;

        public static final int TYPE_BASE_APPLICATION = 1;
        public static final int TYPE_APPLICATION = 2;
        public static final int TYPE_SYSTEM_ALERT = 2003;
        public static final int TYPE_SYSTEM_DIALOG = 2006;
        public static final int TYPE_APPLICATION_PANEL = 1000;
        public static final int TYPE_APPLICATION_ATTACHED_DIALOG = 1003;
        public static final int TYPE_APPLICATION_SUB_PANEL = 1002;
        public static final int TYPE_APPLICATION_OVERLAY = 2038;
        public static final int TYPE_STATUS_BAR = 2000;
        public static final int TYPE_INPUT_METHOD = 2011;
        public static final int TYPE_INPUT_METHOD_DIALOG = 2012;

        public static final int FLAG_ALLOW_LOCK_WHILE_SCREEN_ON = 0x00000001;
        public static final int FLAG_DIM_BEHIND = 0x00000002;
        public static final int FLAG_BLUR_BEHIND = 0x00000004;
        public static final int FLAG_NOT_FOCUSABLE = 0x00000008;
        public static final int FLAG_NOT_TOUCHABLE = 0x00000010;
        public static final int FLAG_NOT_TOUCH_MODAL = 0x00000020;
        public static final int FLAG_KEEP_SCREEN_ON = 0x00000080;
        public static final int FLAG_LAYOUT_IN_SCREEN = 0x00000100;
        public static final int FLAG_LAYOUT_NO_LIMITS = 0x00000200;
        public static final int FLAG_FULLSCREEN = 0x00000400;
        public static final int FLAG_FORCE_NOT_FULLSCREEN = 0x00000800;
        public static final int FLAG_DITHER = 0x00001000;
        public static final int FLAG_SECURE = 0x00002000;
        public static final int FLAG_SCALED = 0x00004000;
        public static final int FLAG_IGNORE_CHEEK_PRESSES = 0x00008000;
        public static final int FLAG_LAYOUT_INSET_DECOR = 0x00010000;
        public static final int FLAG_ALT_FOCUSABLE_IM = 0x00020000;
        public static final int FLAG_WATCH_OUTSIDE_TOUCH = 0x00040000;
        public static final int FLAG_SHOW_WHEN_LOCKED = 0x00080000;
        public static final int FLAG_SHOW_WALLPAPER = 0x00100000;
        public static final int FLAG_TURN_SCREEN_ON = 0x00200000;
        public static final int FLAG_DISMISS_KEYGUARD = 0x00400000;
        public static final int FLAG_SPLIT_TOUCH = 0x00800000;
        public static final int FLAG_HARDWARE_ACCELERATED = 0x01000000;
        public static final int FLAG_LAYOUT_IN_OVERSCAN = 0x02000000;
        public static final int FLAG_TRANSLUCENT_STATUS = 0x04000000;
        public static final int FLAG_TRANSLUCENT_NAVIGATION = 0x08000000;
        public static final int FLAG_LOCAL_FOCUS_MODE = 0x10000000;
        public static final int FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS = 0x80000000;
        public static final int FLAG_TOUCHABLE_WHEN_WAKING = 0x00000040;

        public static final int SOFT_INPUT_STATE_UNSPECIFIED = 0;
        public static final int SOFT_INPUT_STATE_UNCHANGED = 1;
        public static final int SOFT_INPUT_STATE_HIDDEN = 2;
        public static final int SOFT_INPUT_STATE_ALWAYS_HIDDEN = 3;
        public static final int SOFT_INPUT_STATE_VISIBLE = 4;
        public static final int SOFT_INPUT_STATE_ALWAYS_VISIBLE = 5;
        public static final int SOFT_INPUT_ADJUST_UNSPECIFIED = 0x00;
        public static final int SOFT_INPUT_ADJUST_RESIZE = 0x10;
        public static final int SOFT_INPUT_ADJUST_PAN = 0x20;
        public static final int SOFT_INPUT_ADJUST_NOTHING = 0x30;
        public static final int SOFT_INPUT_IS_FORWARD_NAVIGATION = 0x100;
        public static final int SOFT_INPUT_MASK_STATE = 0x0f;
        public static final int SOFT_INPUT_MASK_ADJUST = 0xf0;
        public static final int SOFT_INPUT_MODE_CHANGED = 0x200;

        public static final int LAYOUT_CHANGED = 1 << 0;
        public static final int TYPE_CHANGED = 1 << 1;
        public static final int FLAGS_CHANGED = 1 << 2;
        public static final int ANIMATION_CHANGED = 1 << 3;
        public static final int DIM_AMOUNT_CHANGED = 1 << 4;
        public static final int TITLE_CHANGED = 1 << 5;
        public static final int ALPHA_CHANGED = 1 << 6;
        public static final int MEMORY_TYPE_CHANGED = 1 << 7;
        public static final int SOFT_INPUT_MODE_CHANGED_FLAG = 1 << 8;
        public static final int SCREEN_ORIENTATION_CHANGED = 1 << 9;
        public static final int ROTATION_ANIMATION_CHANGED = 1 << 10;
        public static final int SCREEN_BRIGHTNESS_CHANGED = 1 << 11;
        public static final int FORMAT_CHANGED = 1 << 12;

        public static final int LAYOUT_IN_DISPLAY_CUTOUT_MODE_DEFAULT = 0;
        public static final int LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES = 1;
        public static final int LAYOUT_IN_DISPLAY_CUTOUT_MODE_NEVER = 2;
        public static final int LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS = 3;

        public static final int MEMORY_TYPE_NORMAL = 0;
        public static final int MEMORY_TYPE_HARDWARE = 1;
        public static final int MEMORY_TYPE_GPU = 2;
        public static final int MEMORY_TYPE_PUSH_BUFFERS = 3;
        public static final float BRIGHTNESS_OVERRIDE_NONE = -1.0f;
        public static final float BRIGHTNESS_OVERRIDE_OFF = 0.0f;
        public static final float BRIGHTNESS_OVERRIDE_FULL = 1.0f;

        public int x;
        public int y;
        public int type;
        public int flags;
        public int gravity;
        public int format;
        public int windowAnimations;
        public float alpha = 1.0f;
        public float dimAmount = 0.6f;
        public float screenBrightness = BRIGHTNESS_OVERRIDE_NONE;
        public float buttonBrightness = BRIGHTNESS_OVERRIDE_NONE;
        public int softInputMode;
        public int layoutInDisplayCutoutMode = LAYOUT_IN_DISPLAY_CUTOUT_MODE_DEFAULT;
        public int memoryType = MEMORY_TYPE_NORMAL;
        public int rotationAnimation = -1;
        public int preferredDisplayModeId;
        public float preferredRefreshRate;
        public boolean preferMinimalPostProcessing;
        public float horizontalMargin;
        public float verticalMargin;
        public float horizontalWeight;
        public float verticalWeight;
        public IBinder token;
        public String packageName;
        public int screenOrientation;
        public int systemUiVisibility;

        public void setTitle(CharSequence title) {
            this.title = title;
        }

        public CharSequence getTitle() {
            return this.title;
        }

        public LayoutParams() {
            super();
            this.type = TYPE_APPLICATION;
        }

        public LayoutParams(int type) {
            super();
            this.type = type;
        }

        public LayoutParams(int type, int width, int height) {
            super(width, height);
            this.type = type;
        }

        public LayoutParams(int type, int width, int height, int format, int flags) {
            super(width, height);
            this.type = type;
            this.format = format;
            this.flags = flags;
        }

        public LayoutParams(int type, int width, int height, int format, int flags, int gravity) {
            this(type, width, height, format, flags);
            this.gravity = gravity;
        }

        public LayoutParams(int type, int width, int height, int format, int flags,
                            int gravity, int windowAnimations) {
            this(type, width, height, format, flags, gravity);
            this.windowAnimations = windowAnimations;
        }

        public LayoutParams(ViewGroup.LayoutParams source) {
            super(source);
            this.type = TYPE_APPLICATION;
        }

        public LayoutParams(LayoutParams source) {
            super(source);
            if (source != null) {
                copyFrom(source);
            }
        }

        public int copyFrom(LayoutParams o) {
            if (o == null) return 0;
            x = o.x; y = o.y; type = o.type; flags = o.flags; gravity = o.gravity;
            format = o.format; windowAnimations = o.windowAnimations; alpha = o.alpha;
            dimAmount = o.dimAmount; screenBrightness = o.screenBrightness;
            buttonBrightness = o.buttonBrightness; softInputMode = o.softInputMode;
            layoutInDisplayCutoutMode = o.layoutInDisplayCutoutMode;
            memoryType = o.memoryType; rotationAnimation = o.rotationAnimation;
            preferredDisplayModeId = o.preferredDisplayModeId;
            preferredRefreshRate = o.preferredRefreshRate;
            preferMinimalPostProcessing = o.preferMinimalPostProcessing;
            horizontalMargin = o.horizontalMargin; verticalMargin = o.verticalMargin;
            horizontalWeight = o.horizontalWeight; verticalWeight = o.verticalWeight;
            token = o.token; packageName = o.packageName;
            screenOrientation = o.screenOrientation;
            systemUiVisibility = o.systemUiVisibility;
            return 0;
        }

        public String debug(String prefix) {
            return prefix + "WindowManager.LayoutParams";
        }
    }

    class BadTokenException extends RuntimeException {
        public BadTokenException() {}
        public BadTokenException(String name) { super(name); }
    }
}
