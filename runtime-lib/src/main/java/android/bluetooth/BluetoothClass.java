package android.bluetooth;

/** Guest side BluetoothClass（从宿主已配对设备 major class 投影）。 */
public class BluetoothClass {
    public static final int AUDIO_VIDEO_HEADPHONES = 0x0404;
    public static final int AUDIO_VIDEO_PORTABLE_AUDIO = 0x0406;
    public static final int AUDIO_VIDEO_SPEAKER = 0x0405;

    private final int mClass;

    public BluetoothClass(int bluetoothClass) {
        mClass = bluetoothClass;
    }

    public int getMajorDeviceClass() {
        return mClass & 0x1F00;
    }

    public int getDeviceClass() {
        return mClass;
    }

    public boolean hasService(int service) {
        return (mClass & service) != 0;
    }
}
