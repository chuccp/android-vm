package android.view;

import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/** Input device metadata exposed to applications. */
public final class InputDevice implements Parcelable {
    public static final int SOURCE_CLASS_MASK = 0x000000ff;
    public static final int SOURCE_CLASS_NONE = 0x00000000;
    public static final int SOURCE_CLASS_BUTTON = 0x00000001;
    public static final int SOURCE_CLASS_POINTER = 0x00000002;
    public static final int SOURCE_CLASS_TRACKBALL = 0x00000004;
    public static final int SOURCE_CLASS_POSITION = 0x00000008;
    public static final int SOURCE_CLASS_JOYSTICK = 0x00000010;
    public static final int SOURCE_UNKNOWN = 0x00000000;
    public static final int SOURCE_KEYBOARD = 0x00000100 | SOURCE_CLASS_BUTTON;
    public static final int SOURCE_DPAD = 0x00000200 | SOURCE_CLASS_BUTTON;
    public static final int SOURCE_GAMEPAD = 0x00000400 | SOURCE_CLASS_BUTTON;
    public static final int SOURCE_TOUCHSCREEN = 0x00001000 | SOURCE_CLASS_POINTER;
    public static final int SOURCE_MOUSE = 0x00002000 | SOURCE_CLASS_POINTER;
    public static final int SOURCE_STYLUS = 0x00004000 | SOURCE_CLASS_POINTER;
    public static final int SOURCE_TRACKBALL = 0x00010000 | SOURCE_CLASS_TRACKBALL;
    public static final int SOURCE_MOUSE_RELATIVE = 0x00020000 | SOURCE_CLASS_TRACKBALL;
    public static final int SOURCE_TOUCHPAD = 0x00100000 | SOURCE_CLASS_POSITION;
    public static final int SOURCE_TOUCH_NAVIGATION = 0x00200000;
    public static final int SOURCE_ROTARY_ENCODER = 0x00400000;
    public static final int SOURCE_JOYSTICK = 0x01000000 | SOURCE_CLASS_JOYSTICK;
    public static final int SOURCE_HDMI = 0x02000000 | SOURCE_CLASS_BUTTON;
    public static final int SOURCE_SENSOR = 0x04000000;
    public static final int SOURCE_ANY = 0xffffff00;
    public static final int SOURCE_BLUETOOTH_STYLUS =
            SOURCE_STYLUS | 0x00008000;

    public static final int MOTION_RANGE_X = MotionEvent.AXIS_X;
    public static final int MOTION_RANGE_Y = MotionEvent.AXIS_Y;
    public static final int MOTION_RANGE_PRESSURE = MotionEvent.AXIS_PRESSURE;
    public static final int MOTION_RANGE_SIZE = MotionEvent.AXIS_SIZE;
    public static final int MOTION_RANGE_TOUCH_MAJOR = MotionEvent.AXIS_TOUCH_MAJOR;
    public static final int MOTION_RANGE_TOUCH_MINOR = MotionEvent.AXIS_TOUCH_MINOR;
    public static final int MOTION_RANGE_TOOL_MAJOR = MotionEvent.AXIS_TOOL_MAJOR;
    public static final int MOTION_RANGE_TOOL_MINOR = MotionEvent.AXIS_TOOL_MINOR;
    public static final int MOTION_RANGE_ORIENTATION = MotionEvent.AXIS_ORIENTATION;

    public static final int KEYBOARD_TYPE_NONE = 0;
    public static final int KEYBOARD_TYPE_NON_ALPHABETIC = 1;
    public static final int KEYBOARD_TYPE_ALPHABETIC = 2;

    private static final InputDevice TOUCHSCREEN = new InputDevice(
            0, "VM touchscreen", SOURCE_TOUCHSCREEN, KEYBOARD_TYPE_NONE, false);
    private static final InputDevice KEYBOARD = new InputDevice(
            1, "VM keyboard", SOURCE_KEYBOARD | SOURCE_DPAD,
            KEYBOARD_TYPE_ALPHABETIC, true);

    private final int id;
    private final String name;
    private final int sources;
    private final int keyboardType;
    private final boolean virtual;
    private final ArrayList<MotionRange> motionRanges = new ArrayList<MotionRange>();

    private InputDevice(int id, String name, int sources, int keyboardType, boolean virtual) {
        this.id = id;
        this.name = name;
        this.sources = sources;
        this.keyboardType = keyboardType;
        this.virtual = virtual;
        if ((sources & SOURCE_CLASS_POINTER) != 0) {
            motionRanges.add(new MotionRange(MOTION_RANGE_X, SOURCE_TOUCHSCREEN,
                    0f, 1080f, 0f, 0f, 1f));
            motionRanges.add(new MotionRange(MOTION_RANGE_Y, SOURCE_TOUCHSCREEN,
                    0f, 2400f, 0f, 0f, 1f));
            motionRanges.add(new MotionRange(MOTION_RANGE_PRESSURE, SOURCE_TOUCHSCREEN,
                    0f, 1f, 0f, 0f, 0.01f));
            motionRanges.add(new MotionRange(MOTION_RANGE_TOUCH_MAJOR, SOURCE_TOUCHSCREEN,
                    0f, 1f, 0f, 0f, 0.01f));
            motionRanges.add(new MotionRange(MOTION_RANGE_TOUCH_MINOR, SOURCE_TOUCHSCREEN,
                    0f, 1f, 0f, 0f, 0.01f));
        }
    }

    private InputDevice(Parcel in) {
        id = in.readInt();
        name = in.readString();
        sources = in.readInt();
        keyboardType = in.readInt();
        virtual = in.readInt() != 0;
    }

    public static InputDevice getDevice(int id) {
        if (id == TOUCHSCREEN.id) return TOUCHSCREEN;
        if (id == KEYBOARD.id) return KEYBOARD;
        return null;
    }

    public static int[] getDeviceIds() { return new int[] {0, 1}; }
    public int getId() { return id; }
    public int getControllerNumber() { return id; }
    public int getVendorId() { return 0; }
    public int getProductId() { return id + 1; }
    public String getDescriptor() { return "vm-input-" + id; }
    public String getName() { return name; }
    public int getSources() { return sources; }
    public int getKeyboardType() { return keyboardType; }
    public boolean isVirtual() { return virtual; }
    public boolean isExternal() { return false; }
    public boolean isEnabled() { return true; }
    public boolean hasMicrophone() { return false; }
    public int getAssociatedDisplayId() { return 0; }
    public android.hardware.BatteryState getBatteryState() { return null; }
    public android.hardware.lights.LightsManager getLightsManager() { return null; }
    public android.os.Vibrator getVibrator() { return null; }
    public android.os.VibratorManager getVibratorManager() { return null; }
    public android.hardware.SensorManager getSensorManager() { return null; }
    public KeyCharacterMap getKeyCharacterMap() { return KeyCharacterMap.load(id); }
    public int getKeyCodeForKeyLocation(int location) { return location; }
    public boolean supportsSource(int source) { return (sources & source) == source; }

    public boolean[] hasKeys(int... keys) {
        boolean[] out = new boolean[keys == null ? 0 : keys.length];
        for (int i = 0; i < out.length; i++) out[i] = KeyCharacterMap.deviceHasKey(keys[i]);
        return out;
    }

    public MotionRange getMotionRange(int axis) {
        for (MotionRange range : motionRanges) if (range.axis == axis) return range;
        return null;
    }

    public MotionRange getMotionRange(int axis, int source) {
        for (MotionRange range : motionRanges) {
            if (range.axis == axis && range.isFromSource(source)) return range;
        }
        return null;
    }

    public List<MotionRange> getMotionRanges() {
        return Collections.unmodifiableList(motionRanges);
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(id);
        out.writeString(name);
        out.writeInt(sources);
        out.writeInt(keyboardType);
        out.writeInt(virtual ? 1 : 0);
    }
    @Override public String toString() {
        return "InputDevice{id=" + id + ", name='" + name + "', sources=0x"
                + Integer.toHexString(sources) + '}';
    }

    public static final class MotionRange {
        private final int axis;
        private final int source;
        private final float min;
        private final float max;
        private final float flat;
        private final float fuzz;
        private final float resolution;

        private MotionRange(int axis, int source, float min, float max,
                            float flat, float fuzz, float resolution) {
            this.axis = axis;
            this.source = source;
            this.min = min;
            this.max = max;
            this.flat = flat;
            this.fuzz = fuzz;
            this.resolution = resolution;
        }
        public int getAxis() { return axis; }
        public int getSource() { return source; }
        public float getMin() { return min; }
        public float getMax() { return max; }
        public float getRange() { return max - min; }
        public float getFlat() { return flat; }
        public float getFuzz() { return fuzz; }
        public float getResolution() { return resolution; }
        public boolean isFromSource(int value) { return (source & value) == value; }
    }

    public static final class ViewBehavior {
        private final InputDevice device;
        private ViewBehavior(InputDevice device) { this.device = device; }
        public boolean shouldSmoothScroll(int axis, int source) {
            return device != null && device.supportsSource(source) && axis >= 0;
        }
    }

    public static final Parcelable.Creator<InputDevice> CREATOR =
            new Parcelable.Creator<InputDevice>() {
                @Override public InputDevice createFromParcel(Parcel in) {
                    return new InputDevice(in);
                }
                @Override public InputDevice[] newArray(int size) {
                    return new InputDevice[size];
                }
            };
}
