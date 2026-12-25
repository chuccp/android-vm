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
    public static final int TYPE_BUILTIN_MIC = 15;

    private final int mId;
    private final int mType;
    private final boolean mSource;
    private final boolean mSink;
    private final String mProductName;

    public AudioDeviceInfo(int id, int type, boolean source, boolean sink, String productName) {
        mId = id;
        mType = type;
        mSource = source;
        mSink = sink;
        mProductName = productName == null ? "" : productName;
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
        return "";
    }

    public int[] getChannelCounts() {
        return new int[] {2};
    }

    public int[] getSampleRates() {
        return new int[] {44100, 48000};
    }

    @Override
    public String toString() {
        return "AudioDeviceInfo(id=" + mId + ", type=" + mType + ")";
    }
}
