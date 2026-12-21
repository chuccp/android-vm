package android.view;

/**
 * Guest 侧 android.view.InputDevice（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class InputDevice implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int KEYBOARD_TYPE_ALPHABETIC = 2;
    public static final int KEYBOARD_TYPE_NONE = 0;
    public static final int KEYBOARD_TYPE_NON_ALPHABETIC = 1;
    public static final int MOTION_RANGE_ORIENTATION = 8;
    public static final int MOTION_RANGE_PRESSURE = 2;
    public static final int MOTION_RANGE_SIZE = 3;
    public static final int MOTION_RANGE_TOOL_MAJOR = 6;
    public static final int MOTION_RANGE_TOOL_MINOR = 7;
    public static final int MOTION_RANGE_TOUCH_MAJOR = 4;
    public static final int MOTION_RANGE_TOUCH_MINOR = 5;
    public static final int MOTION_RANGE_X = 0;
    public static final int MOTION_RANGE_Y = 1;
    public static final int SOURCE_ANY = -256;
    public static final int SOURCE_BLUETOOTH_STYLUS = 49154;
    public static final int SOURCE_CLASS_BUTTON = 1;
    public static final int SOURCE_CLASS_JOYSTICK = 16;
    public static final int SOURCE_CLASS_MASK = 255;
    public static final int SOURCE_CLASS_NONE = 0;
    public static final int SOURCE_CLASS_POINTER = 2;
    public static final int SOURCE_CLASS_POSITION = 8;
    public static final int SOURCE_CLASS_TRACKBALL = 4;
    public static final int SOURCE_DPAD = 513;
    public static final int SOURCE_GAMEPAD = 1025;
    public static final int SOURCE_HDMI = 33554433;
    public static final int SOURCE_JOYSTICK = 16777232;
    public static final int SOURCE_KEYBOARD = 257;
    public static final int SOURCE_MOUSE = 8194;
    public static final int SOURCE_MOUSE_RELATIVE = 131076;
    public static final int SOURCE_ROTARY_ENCODER = 4194304;
    public static final int SOURCE_SENSOR = 67108864;
    public static final int SOURCE_STYLUS = 16386;
    public static final int SOURCE_TOUCHPAD = 1048584;
    public static final int SOURCE_TOUCHSCREEN = 4098;
    public static final int SOURCE_TOUCH_NAVIGATION = 2097152;
    public static final int SOURCE_TRACKBALL = 65540;
    public static final int SOURCE_UNKNOWN = 0;

    private static final int DEFAULT_DEVICE_ID = 0;
    private static final android.view.InputDevice DEFAULT_DEVICE =
            new android.view.InputDevice(
                    DEFAULT_DEVICE_ID,
                    "Virtual Touchscreen",
                    SOURCE_TOUCHSCREEN,
                    KEYBOARD_TYPE_NONE,
                    "vm-touchscreen-0",
                    0x0002,
                    0x0001);

    private int mId;
    private String mName;
    private int mSources;
    private int mKeyboardType;
    private String mDescriptor;
    private int mVendorId;
    private int mProductId;

    public InputDevice() {
        this(DEFAULT_DEVICE_ID, "Virtual Touchscreen", SOURCE_TOUCHSCREEN,
                KEYBOARD_TYPE_NONE, "vm-touchscreen-0", 0x0002, 0x0001);
    }

    private InputDevice(int id, String name, int sources, int keyboardType,
                        String descriptor, int vendorId, int productId) {
        mId = id;
        mName = name;
        mSources = sources;
        mKeyboardType = keyboardType;
        mDescriptor = descriptor;
        mVendorId = vendorId;
        mProductId = productId;
    }

    public static android.view.InputDevice getDevice(int id) {
        return id == DEFAULT_DEVICE_ID ? DEFAULT_DEVICE : null;
    }

    public static int[] getDeviceIds() {
        return new int[] { DEFAULT_DEVICE_ID };
    }

    public int getId() {
        return mId;
    }

    public int getControllerNumber() {
        return 0;
    }

    public int getVendorId() {
        return mVendorId;
    }

    public int getProductId() {
        return mProductId;
    }

    public java.lang.String getDescriptor() {
        return mDescriptor;
    }

    public boolean isVirtual() {
        return false;
    }

    public boolean isExternal() {
        return false;
    }

    public java.lang.String getName() {
        return mName;
    }

    public int getSources() {
        return mSources;
    }

    public boolean supportsSource(int source) {
        return (mSources & source) == source;
    }

    public int getKeyboardType() {
        return mKeyboardType;
    }

    public android.view.KeyCharacterMap getKeyCharacterMap() {
        return null;
    }

    public boolean[] hasKeys(int[] a0) {
        return null;
    }

    public int getKeyCodeForKeyLocation(int a0) {
        return 0;
    }

    public android.view.InputDevice.MotionRange getMotionRange(int a0) {
        return null;
    }

    public android.view.InputDevice.MotionRange getMotionRange(int a0, int a1) {
        return null;
    }

    public java.util.List getMotionRanges() {
        return null;
    }

    public android.os.Vibrator getVibrator() {
        return null;
    }

    public android.os.VibratorManager getVibratorManager() {
        return null;
    }

    public android.hardware.BatteryState getBatteryState() {
        return null;
    }

    public android.hardware.lights.LightsManager getLightsManager() {
        return null;
    }

    public android.hardware.SensorManager getSensorManager() {
        return null;
    }

    public boolean isEnabled() {
        return false;
    }

    public boolean hasMicrophone() {
        return false;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int describeContents() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }

    public final class MotionRange {

        public MotionRange() {
        }

        public int getAxis() {
            return 0;
        }

        public int getSource() {
            return 0;
        }

        public boolean isFromSource(int a0) {
            return false;
        }

        public float getMin() {
            return 0.0f;
        }

        public float getMax() {
            return 0.0f;
        }

        public float getRange() {
            return 0.0f;
        }

        public float getFlat() {
            return 0.0f;
        }

        public float getFuzz() {
            return 0.0f;
        }

        public float getResolution() {
            return 0.0f;
        }
    }

    public final class ViewBehavior {

        public ViewBehavior() {
        }

        public boolean shouldSmoothScroll(int a0, int a1) {
            return false;
        }
    }
}
