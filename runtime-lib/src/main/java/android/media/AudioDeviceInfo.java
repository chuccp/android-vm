package android.media;

/**
 * Guest 侧 android.media.AudioDeviceInfo（lib owner，最小面）。
 *
 * <p>音频设备描述（类型/方向/名称）。AudioManager.getDevices 以它为元素类型，
 * 缺类会让返回类型解析失败。
 */
public class AudioDeviceInfo {

    public static final int TYPE_UNKNOWN = 0;
    public static final int TYPE_BUILTIN_EARPIECE = 1;
    public static final int TYPE_BUILTIN_SPEAKER = 2;
    public static final int TYPE_WIRED_HEADSET = 3;
    public static final int TYPE_WIRED_HEADPHONES = 4;
    public static final int TYPE_BLUETOOTH_SCO = 7;
    public static final int TYPE_BLUETOOTH_A2DP = 8;
    public static final int TYPE_HDMI = 9;
    public static final int TYPE_HDMI_ARC = 10;
    public static final int TYPE_USB_DEVICE = 11;
    public static final int TYPE_USB_ACCESSORY = 12;
    public static final int TYPE_DOCK = 13;
    public static final int TYPE_FM = 14;
    public static final int TYPE_BUILTIN_MIC = 15;
    public static final int TYPE_FM_TUNER = 16;
    public static final int TYPE_TV_TUNER = 17;
    public static final int TYPE_TELEPHONY = 18;
    public static final int TYPE_AUX_LINE = 19;
    public static final int TYPE_IP = 20;
    public static final int TYPE_BUS = 21;
    public static final int TYPE_USB_HEADSET = 22;
    public static final int TYPE_HEARING_AID = 23;
    public static final int TYPE_BUILTIN_SPEAKER_SAFE = 24;
    public static final int TYPE_REMOTE_SUBMIX = 25;
    public static final int TYPE_BLE_HEADSET = 26;
    public static final int TYPE_BLE_SPEAKER = 27;
    public static final int TYPE_ECHO_REFERENCE = 28;
    public static final int TYPE_HDMI_EARC = 29;
    public static final int TYPE_BLE_BROADCAST = 30;

    private final int mId;
    private final int mType;
    private final boolean mSource;
    private final boolean mSink;
    private final String mProductName;
    private final String mAddress;

    public AudioDeviceInfo(int id, int type, boolean source, boolean sink, String productName) {
        this(id, type, source, sink, productName, "");
    }

    public AudioDeviceInfo(int id, int type, boolean source, boolean sink, String productName,
                           String address) {
        mId = id;
        mType = type;
        mSource = source;
        mSink = sink;
        mProductName = productName == null ? "" : productName;
        mAddress = address == null ? "" : address;
    }

    public int getId() {
        return mId;
    }

    public int getType() {
        return mType;
    }

    public boolean isSource() {
        return mSource;
    }

    public boolean isSink() {
        return mSink;
    }

    public CharSequence getProductName() {
        return mProductName;
    }

    public int getInternalType() {
        return mType;
    }

    public String getAddress() {
        return mAddress;
    }

    public int[] getChannelCounts() {
        return mSource ? new int[] {1, 2} : new int[] {2};
    }

    public int[] getSampleRates() {
        return new int[] {44100, 48000};
    }

    public int[] getEncodings() {
        return new int[] {android.media.AudioFormat.ENCODING_PCM_16BIT};
    }

    @Override
    public String toString() {
        return "AudioDeviceInfo(id=" + mId + ", type=" + mType + ")";
    }
}
