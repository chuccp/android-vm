package android.media;

/** Guest 侧 android.media.AudioFormat（真实字段 + Builder 语义）。 */
public final class AudioFormat implements android.os.Parcelable {

    public static final int CHANNEL_CONFIGURATION_DEFAULT = 1;
    public static final int CHANNEL_CONFIGURATION_INVALID = 0;
    public static final int CHANNEL_CONFIGURATION_MONO = 2;
    public static final int CHANNEL_CONFIGURATION_STEREO = 3;
    public static final int CHANNEL_INVALID = 0;
    public static final int CHANNEL_IN_BACK = 32;
    public static final int CHANNEL_IN_BACK_PROCESSED = 512;
    public static final int CHANNEL_IN_DEFAULT = 1;
    public static final int CHANNEL_IN_FRONT = 16;
    public static final int CHANNEL_IN_FRONT_PROCESSED = 256;
    public static final int CHANNEL_IN_LEFT = 4;
    public static final int CHANNEL_IN_LEFT_PROCESSED = 64;
    public static final int CHANNEL_IN_MONO = 16;
    public static final int CHANNEL_IN_PRESSURE = 1024;
    public static final int CHANNEL_IN_RIGHT = 8;
    public static final int CHANNEL_IN_RIGHT_PROCESSED = 128;
    public static final int CHANNEL_IN_STEREO = 12;
    public static final int CHANNEL_IN_VOICE_DNLINK = 32768;
    public static final int CHANNEL_IN_VOICE_UPLINK = 16384;
    public static final int CHANNEL_IN_X_AXIS = 2048;
    public static final int CHANNEL_IN_Y_AXIS = 4096;
    public static final int CHANNEL_IN_Z_AXIS = 8192;
    public static final int CHANNEL_OUT_5POINT1 = 252;
    public static final int CHANNEL_OUT_5POINT1POINT2 = 3145980;
    public static final int CHANNEL_OUT_5POINT1POINT4 = 737532;
    public static final int CHANNEL_OUT_6POINT1 = 1276;
    public static final int CHANNEL_OUT_7POINT1 = 1020;
    public static final int CHANNEL_OUT_7POINT1POINT2 = 3152124;
    public static final int CHANNEL_OUT_7POINT1POINT4 = 743676;
    public static final int CHANNEL_OUT_7POINT1_SURROUND = 6396;
    public static final int CHANNEL_OUT_9POINT1POINT4 = 202070268;
    public static final int CHANNEL_OUT_9POINT1POINT6 = 205215996;
    public static final int CHANNEL_OUT_BACK_CENTER = 1024;
    public static final int CHANNEL_OUT_BACK_LEFT = 64;
    public static final int CHANNEL_OUT_BACK_RIGHT = 128;
    public static final int CHANNEL_OUT_BOTTOM_FRONT_CENTER = 8388608;
    public static final int CHANNEL_OUT_BOTTOM_FRONT_LEFT = 4194304;
    public static final int CHANNEL_OUT_BOTTOM_FRONT_RIGHT = 16777216;
    public static final int CHANNEL_OUT_DEFAULT = 1;
    public static final int CHANNEL_OUT_FRONT_CENTER = 16;
    public static final int CHANNEL_OUT_FRONT_LEFT = 4;
    public static final int CHANNEL_OUT_FRONT_LEFT_OF_CENTER = 256;
    public static final int CHANNEL_OUT_FRONT_RIGHT = 8;
    public static final int CHANNEL_OUT_FRONT_RIGHT_OF_CENTER = 512;
    public static final int CHANNEL_OUT_FRONT_WIDE_LEFT = 67108864;
    public static final int CHANNEL_OUT_FRONT_WIDE_RIGHT = 134217728;
    public static final int CHANNEL_OUT_LOW_FREQUENCY = 32;
    public static final int CHANNEL_OUT_LOW_FREQUENCY_2 = 33554432;
    public static final int CHANNEL_OUT_MONO = 4;
    public static final int CHANNEL_OUT_QUAD = 204;
    public static final int CHANNEL_OUT_SIDE_LEFT = 2048;
    public static final int CHANNEL_OUT_SIDE_RIGHT = 4096;
    public static final int CHANNEL_OUT_STEREO = 12;
    public static final int CHANNEL_OUT_SURROUND = 1052;
    public static final int CHANNEL_OUT_TOP_BACK_CENTER = 262144;
    public static final int CHANNEL_OUT_TOP_BACK_LEFT = 131072;
    public static final int CHANNEL_OUT_TOP_BACK_RIGHT = 524288;
    public static final int CHANNEL_OUT_TOP_CENTER = 8192;
    public static final int CHANNEL_OUT_TOP_FRONT_CENTER = 32768;
    public static final int CHANNEL_OUT_TOP_FRONT_LEFT = 16384;
    public static final int CHANNEL_OUT_TOP_FRONT_RIGHT = 65536;
    public static final int CHANNEL_OUT_TOP_SIDE_LEFT = 1048576;
    public static final int CHANNEL_OUT_TOP_SIDE_RIGHT = 2097152;
    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int ENCODING_AAC_ELD = 15;
    public static final int ENCODING_AAC_HE_V1 = 11;
    public static final int ENCODING_AAC_HE_V2 = 12;
    public static final int ENCODING_AAC_LC = 10;
    public static final int ENCODING_AAC_XHE = 16;
    public static final int ENCODING_AC3 = 5;
    public static final int ENCODING_AC4 = 17;
    public static final int ENCODING_DEFAULT = 1;
    public static final int ENCODING_DOLBY_MAT = 19;
    public static final int ENCODING_DOLBY_TRUEHD = 14;
    public static final int ENCODING_DRA = 28;
    public static final int ENCODING_DSD = 31;
    public static final int ENCODING_DTS = 7;
    public static final int ENCODING_DTS_HD = 8;
    public static final int ENCODING_DTS_HD_MA = 29;
    public static final int ENCODING_DTS_UHD = 27;
    public static final int ENCODING_DTS_UHD_P1 = 27;
    public static final int ENCODING_DTS_UHD_P2 = 30;
    public static final int ENCODING_E_AC3 = 6;
    public static final int ENCODING_E_AC3_JOC = 18;
    public static final int ENCODING_IEC61937 = 13;
    public static final int ENCODING_INVALID = 0;
    public static final int ENCODING_MP3 = 9;
    public static final int ENCODING_MPEGH_BL_L3 = 23;
    public static final int ENCODING_MPEGH_BL_L4 = 24;
    public static final int ENCODING_MPEGH_LC_L3 = 25;
    public static final int ENCODING_MPEGH_LC_L4 = 26;
    public static final int ENCODING_OPUS = 20;
    public static final int ENCODING_PCM_16BIT = 2;
    public static final int ENCODING_PCM_24BIT_PACKED = 21;
    public static final int ENCODING_PCM_32BIT = 22;
    public static final int ENCODING_PCM_8BIT = 3;
    public static final int ENCODING_PCM_FLOAT = 4;
    public static final int SAMPLE_RATE_UNSPECIFIED = 0;

    private final int encoding;
    private final int sampleRate;
    private final int channelMask;
    private final int channelIndexMask;
    private final int channelCount;

    public AudioFormat() {
        this(ENCODING_DEFAULT, SAMPLE_RATE_UNSPECIFIED, CHANNEL_OUT_DEFAULT, 0, 0);
    }

    public AudioFormat(int encoding, int sampleRate, int channelMask, int channelIndexMask) {
        this(encoding, sampleRate, channelMask, channelIndexMask, 0);
    }

    private AudioFormat(int encoding, int sampleRate, int channelMask, int channelIndexMask, int channelCount) {
        this.encoding = encoding;
        this.sampleRate = sampleRate;
        this.channelMask = channelMask;
        this.channelIndexMask = channelIndexMask;
        int count = channelCount;
        if (count == 0) {
            int mask = channelMask != 0 ? channelMask : channelIndexMask;
            while (mask != 0) {
                count += (mask & 1);
                mask >>>= 1;
            }
        }
        this.channelCount = count > 0 ? count : 1;
    }

    public int getEncoding() { return encoding; }
    public int getSampleRate() { return sampleRate; }
    public int getChannelMask() { return channelMask; }
    public int getChannelIndexMask() { return channelIndexMask; }
    public int getChannelCount() { return channelCount; }

    public int getFrameSizeInBytes() {
        int bytes = (encoding == ENCODING_PCM_8BIT) ? 1 : (encoding == ENCODING_PCM_FLOAT || encoding == ENCODING_PCM_32BIT) ? 4 : 2;
        return bytes * channelCount;
    }

    public boolean equals(java.lang.Object o) {
        if (!(o instanceof AudioFormat)) return false;
        AudioFormat a = (AudioFormat) o;
        return a.encoding == encoding && a.sampleRate == sampleRate && a.channelMask == channelMask
                && a.channelIndexMask == channelIndexMask && a.channelCount == channelCount;
    }

    public int hashCode() {
        return ((encoding * 31 + sampleRate) * 31 + channelMask) * 31 + channelIndexMask;
    }

    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {}
    public java.lang.String toString() {
        return "AudioFormat{enc=" + encoding + ",rate=" + sampleRate + ",mask=" + channelMask + ",count=" + channelCount + "}";
    }

    public static class Builder {
        private int encoding = ENCODING_DEFAULT;
        private int sampleRate = SAMPLE_RATE_UNSPECIFIED;
        private int channelMask = CHANNEL_OUT_DEFAULT;
        private int channelIndexMask = 0;
        private int channelCount = 0;

        public Builder() {}

        public Builder(android.media.AudioFormat base) {
            if (base != null) {
                encoding = base.encoding;
                sampleRate = base.sampleRate;
                channelMask = base.channelMask;
                channelIndexMask = base.channelIndexMask;
                channelCount = base.channelCount;
            }
        }

        public android.media.AudioFormat build() {
            return new AudioFormat(encoding, sampleRate, channelMask, channelIndexMask, channelCount);
        }

        public android.media.AudioFormat.Builder setEncoding(int value) { encoding = value; return this; }
        public android.media.AudioFormat.Builder setChannelMask(int mask) { channelMask = mask; return this; }
        public android.media.AudioFormat.Builder setChannelIndexMask(int mask) { channelIndexMask = mask; return this; }
        public android.media.AudioFormat.Builder setSampleRate(int rate) { sampleRate = rate; return this; }
    }
}
