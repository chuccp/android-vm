package android.media;

/**
 * Guest 侧 android.media.AudioDeviceAttributes（AOSP 公开面补齐）。
 *
 * <p>仅承载 {@link AudioManager#getAudioDevicesForAttributes(AudioAttributes)}
 * 的返回类型签名；VM 无真实音频路由设备，不伪造设备数据。
 */
public class AudioDeviceAttributes {

    public static final int ROLE_NONE = 0;
    public static final int ROLE_INPUT = 1;
    public static final int ROLE_OUTPUT = 2;

    private final int mRole;
    private final int mType;
    private final String mName;
    private final String mAddress;

    public AudioDeviceAttributes(int role, int type, String name, String address) {
        mRole = role;
        mType = type;
        mName = name == null ? "" : name;
        mAddress = address == null ? "" : address;
    }

    public int getRole() {
        return mRole;
    }

    public int getType() {
        return mType;
    }

    public String getName() {
        return mName;
    }

    public String getAddress() {
        return mAddress;
    }

    public String getVolumeControlId() {
        return null;
    }
}