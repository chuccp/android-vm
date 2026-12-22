package android.media;

import android.util.Range;

/** Guest 侧 android.media.MediaCodecInfo（AOSP 公开面，含编解码能力描述）。 */
public final class MediaCodecInfo {
    private String name;
    private String canonicalName;
    private boolean encoder;
    private boolean vendor;
    private boolean softwareOnly;
    private boolean hardwareAccelerated;
    private String[] supportedTypes;
    private CodecCapabilities capabilities;

    public MediaCodecInfo() {
    }

    public MediaCodecInfo(String name, String[] supportedTypes, CodecCapabilities capabilities) {
        this(name, false, false, true, false, supportedTypes, capabilities);
    }

    public MediaCodecInfo(String name, boolean encoder, boolean vendor, boolean softwareOnly,
            boolean hardwareAccelerated, String[] supportedTypes, CodecCapabilities capabilities) {
        this.name = name;
        this.canonicalName = name;
        this.encoder = encoder;
        this.vendor = vendor;
        this.softwareOnly = softwareOnly;
        this.hardwareAccelerated = hardwareAccelerated;
        this.supportedTypes = supportedTypes;
        this.capabilities = capabilities;
    }

    public java.lang.String getName() { return name; }
    public java.lang.String getCanonicalName() { return canonicalName != null ? canonicalName : name; }
    public boolean isAlias() { return false; }
    public boolean isEncoder() { return encoder; }
    public boolean isVendor() { return vendor; }
    public boolean isSoftwareOnly() { return softwareOnly; }
    public boolean isHardwareAccelerated() { return hardwareAccelerated; }
    public java.lang.String[] getSupportedTypes() { return supportedTypes; }

    public android.media.MediaCodecInfo.CodecCapabilities getCapabilitiesForType(java.lang.String mime) {
        if (capabilities != null) return capabilities;
        return null;
    }

    public static final class AudioCapabilities {
        private final Range<Integer> bitrateRange;
        private final int[] supportedSampleRates;
        private final Range<Integer>[] supportedSampleRateRanges;
        private final int maxInputChannels;
        private final int minInputChannels = 1;

        public AudioCapabilities() {
            this(new Range<Integer>(0, 512000), new int[]{8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000}, 2);
        }

        @SuppressWarnings("unchecked")
        public AudioCapabilities(Range<Integer> bitrateRange, int[] sampleRates, int maxChannels) {
            this.bitrateRange = bitrateRange;
            this.supportedSampleRates = sampleRates;
            Range<Integer>[] ranges = (Range<Integer>[]) new Range[1];
            ranges[0] = new Range<Integer>(8000, 48000);
            this.supportedSampleRateRanges = ranges;
            this.maxInputChannels = maxChannels;
        }

        public android.util.Range getBitrateRange() { return bitrateRange; }
        public int[] getSupportedSampleRates() { return supportedSampleRates; }
        public android.util.Range[] getSupportedSampleRateRanges() { return supportedSampleRateRanges; }
        public int getMaxInputChannelCount() { return maxInputChannels; }
        public int getMinInputChannelCount() { return minInputChannels; }
        public android.util.Range[] getInputChannelCountRanges() {
            Range<Integer>[] r = new Range[1];
            r[0] = new Range<Integer>(minInputChannels, maxInputChannels);
            return r;
        }
        public boolean isSampleRateSupported(int rate) {
            if (supportedSampleRates != null) {
                for (int i = 0; i < supportedSampleRates.length; i++) {
                    if (supportedSampleRates[i] == rate) return true;
                }
            }
            return rate >= 8000 && rate <= 48000;
        }
    }

    public static final class CodecCapabilities {
        public static final int COLOR_FormatSurface = 2130708361;
        public static final int COLOR_FormatYUV420Flexible = 2135033992;
        public static final java.lang.String FEATURE_AdaptivePlayback = "adaptive-playback";
        public static final java.lang.String FEATURE_SecurePlayback = "secure-playback";
        public static final java.lang.String FEATURE_TunneledPlayback = "tunneled-playback";
        public static final java.lang.String FEATURE_LowLatency = "low-latency";
        public int[] colorFormats = null;
        public android.media.MediaCodecInfo.CodecProfileLevel[] profileLevels = null;

        private String mimeType;
        private int maxSupportedInstances = 16;
        private AudioCapabilities audioCapabilities;
        private VideoCapabilities videoCapabilities;
        private EncoderCapabilities encoderCapabilities;
        private String[] features = new String[0];

        public CodecCapabilities() {
        }

        public CodecCapabilities(String mimeType, int[] colorFormats, CodecProfileLevel[] profileLevels,
                AudioCapabilities audioCaps, VideoCapabilities videoCaps) {
            this.mimeType = mimeType;
            this.colorFormats = colorFormats;
            this.profileLevels = profileLevels;
            this.audioCapabilities = audioCaps;
            this.videoCapabilities = videoCaps;
        }

        public boolean isFeatureSupported(java.lang.String feature) {
            if (feature == null || features == null) return false;
            for (int i = 0; i < features.length; i++) {
                if (feature.equals(features[i])) return true;
            }
            return false;
        }

        public boolean isFeatureRequired(java.lang.String feature) { return false; }
        public boolean isFormatSupported(android.media.MediaFormat format) { return format != null; }
        public android.media.MediaFormat getDefaultFormat() { return null; }
        public java.lang.String getMimeType() { return mimeType; }
        public int getMaxSupportedInstances() { return maxSupportedInstances; }
        public android.media.MediaCodecInfo.AudioCapabilities getAudioCapabilities() { return audioCapabilities; }
        public android.media.MediaCodecInfo.EncoderCapabilities getEncoderCapabilities() { return encoderCapabilities; }
        public android.media.MediaCodecInfo.VideoCapabilities getVideoCapabilities() { return videoCapabilities; }

        public static android.media.MediaCodecInfo.CodecCapabilities createFromProfileLevel(java.lang.String mime, int profile, int level) {
            CodecProfileLevel pl = new CodecProfileLevel();
            pl.profile = profile;
            pl.level = level;
            return new CodecCapabilities(mime, null, new CodecProfileLevel[]{pl}, null, null);
        }
    }

    public static final class CodecProfileLevel {
        public static final int AACObjectELD = 39;
        public static final int AACObjectERLC = 17;
        public static final int AACObjectERScalable = 20;
        public static final int AACObjectHE = 5;
        public static final int AACObjectHE_PS = 29;
        public static final int AACObjectLC = 2;
        public static final int AACObjectLD = 23;
        public static final int AACObjectLTP = 4;
        public static final int AACObjectMain = 1;
        public static final int AACObjectSSR = 3;
        public static final int AACObjectScalable = 6;
        public static final int AACObjectXHE = 42;
        public static final int AC4Level0 = 1;
        public static final int AC4Level1 = 2;
        public static final int AC4Level2 = 4;
        public static final int AC4Level3 = 8;
        public static final int AC4Level4 = 16;
        public static final int AC4Profile00 = 257;
        public static final int AC4Profile10 = 513;
        public static final int AC4Profile11 = 514;
        public static final int AC4Profile21 = 1026;
        public static final int AC4Profile22 = 1028;
        public static final int AV1Level2 = 1;
        public static final int AV1Level21 = 2;
        public static final int AV1Level22 = 4;
        public static final int AV1Level23 = 8;
        public static final int AV1Level3 = 16;
        public static final int AV1Level31 = 32;
        public static final int AV1Level32 = 64;
        public static final int AV1Level33 = 128;
        public static final int AV1Level4 = 256;
        public static final int AV1Level41 = 512;
        public static final int AV1Level42 = 1024;
        public static final int AV1Level43 = 2048;
        public static final int AV1Level5 = 4096;
        public static final int AV1Level51 = 8192;
        public static final int AV1Level52 = 16384;
        public static final int AV1Level53 = 32768;
        public static final int AV1Level6 = 65536;
        public static final int AV1Level61 = 131072;
        public static final int AV1Level62 = 262144;
        public static final int AV1Level63 = 524288;
        public static final int AV1Level7 = 1048576;
        public static final int AV1Level71 = 2097152;
        public static final int AV1Level72 = 4194304;
        public static final int AV1Level73 = 8388608;
        public static final int AV1ProfileMain10 = 2;
        public static final int AV1ProfileMain10HDR10 = 4096;
        public static final int AV1ProfileMain10HDR10Plus = 8192;
        public static final int AV1ProfileMain8 = 1;
        public static final int AVCLevel1 = 1;
        public static final int AVCLevel11 = 4;
        public static final int AVCLevel12 = 8;
        public static final int AVCLevel13 = 16;
        public static final int AVCLevel1b = 2;
        public static final int AVCLevel2 = 32;
        public static final int AVCLevel21 = 64;
        public static final int AVCLevel22 = 128;
        public static final int AVCLevel3 = 256;
        public static final int AVCLevel31 = 512;
        public static final int AVCLevel32 = 1024;
        public static final int AVCLevel4 = 2048;
        public static final int AVCLevel41 = 4096;
        public static final int AVCLevel42 = 8192;
        public static final int AVCLevel5 = 16384;
        public static final int AVCLevel51 = 32768;
        public static final int AVCLevel52 = 65536;
        public static final int AVCLevel6 = 131072;
        public static final int AVCLevel61 = 262144;
        public static final int AVCLevel62 = 524288;
        public static final int AVCProfileBaseline = 1;
        public static final int AVCProfileConstrainedBaseline = 65536;
        public static final int AVCProfileConstrainedHigh = 524288;
        public static final int AVCProfileExtended = 4;
        public static final int AVCProfileHigh = 8;
        public static final int AVCProfileHigh10 = 16;
        public static final int AVCProfileHigh422 = 32;
        public static final int AVCProfileHigh444 = 64;
        public static final int AVCProfileMain = 2;
        public static final int DTS_HDProfileHRA = 1;
        public static final int DTS_HDProfileLBR = 2;
        public static final int DTS_HDProfileMA = 4;
        public static final int DTS_UHDProfileP1 = 1;
        public static final int DTS_UHDProfileP2 = 2;
        public static final int DolbyVisionLevel8k30 = 1024;
        public static final int DolbyVisionLevel8k60 = 2048;
        public static final int DolbyVisionLevelFhd24 = 4;
        public static final int DolbyVisionLevelFhd30 = 8;
        public static final int DolbyVisionLevelFhd60 = 16;
        public static final int DolbyVisionLevelHd24 = 1;
        public static final int DolbyVisionLevelHd30 = 2;
        public static final int DolbyVisionLevelUhd120 = 512;
        public static final int DolbyVisionLevelUhd24 = 32;
        public static final int DolbyVisionLevelUhd30 = 64;
        public static final int DolbyVisionLevelUhd48 = 128;
        public static final int DolbyVisionLevelUhd60 = 256;
        public static final int DolbyVisionProfileDvav110 = 1024;
        public static final int DolbyVisionProfileDvavPen = 2;
        public static final int DolbyVisionProfileDvavPer = 1;
        public static final int DolbyVisionProfileDvavSe = 512;
        public static final int DolbyVisionProfileDvheDen = 8;
        public static final int DolbyVisionProfileDvheDer = 4;
        public static final int DolbyVisionProfileDvheDtb = 128;
        public static final int DolbyVisionProfileDvheDth = 64;
        public static final int DolbyVisionProfileDvheDtr = 16;
        public static final int DolbyVisionProfileDvheSt = 256;
        public static final int DolbyVisionProfileDvheStn = 32;
        public static final int H263Level10 = 1;
        public static final int H263Level20 = 2;
        public static final int H263Level30 = 4;
        public static final int H263Level40 = 8;
        public static final int H263Level45 = 16;
        public static final int H263Level50 = 32;
        public static final int H263Level60 = 64;
        public static final int H263Level70 = 128;
        public static final int H263ProfileBackwardCompatible = 4;
        public static final int H263ProfileBaseline = 1;
        public static final int H263ProfileH320Coding = 2;
        public static final int H263ProfileHighCompression = 32;
        public static final int H263ProfileHighLatency = 256;
        public static final int H263ProfileISWV2 = 8;
        public static final int H263ProfileISWV3 = 16;
        public static final int H263ProfileInterlace = 128;
        public static final int H263ProfileInternet = 64;
        public static final int HEVCHighTierLevel1 = 2;
        public static final int HEVCHighTierLevel2 = 8;
        public static final int HEVCHighTierLevel21 = 32;
        public static final int HEVCHighTierLevel3 = 128;
        public static final int HEVCHighTierLevel31 = 512;
        public static final int HEVCHighTierLevel4 = 2048;
        public static final int HEVCHighTierLevel41 = 8192;
        public static final int HEVCHighTierLevel5 = 32768;
        public static final int HEVCHighTierLevel51 = 131072;
        public static final int HEVCHighTierLevel52 = 524288;
        public static final int HEVCHighTierLevel6 = 2097152;
        public static final int HEVCHighTierLevel61 = 8388608;
        public static final int HEVCHighTierLevel62 = 33554432;
        public static final int HEVCMainTierLevel1 = 1;
        public static final int HEVCMainTierLevel2 = 4;
        public static final int HEVCMainTierLevel21 = 16;
        public static final int HEVCMainTierLevel3 = 64;
        public static final int HEVCMainTierLevel31 = 256;
        public static final int HEVCMainTierLevel4 = 1024;
        public static final int HEVCMainTierLevel41 = 4096;
        public static final int HEVCMainTierLevel5 = 16384;
        public static final int HEVCMainTierLevel51 = 65536;
        public static final int HEVCMainTierLevel52 = 262144;
        public static final int HEVCMainTierLevel6 = 1048576;
        public static final int HEVCMainTierLevel61 = 4194304;
        public static final int HEVCMainTierLevel62 = 16777216;
        public static final int HEVCProfileMain = 1;
        public static final int HEVCProfileMain10 = 2;
        public static final int HEVCProfileMain10HDR10 = 4096;
        public static final int HEVCProfileMain10HDR10Plus = 8192;
        public static final int HEVCProfileMainStill = 4;
        public static final int MPEG2LevelH14 = 2;
        public static final int MPEG2LevelHL = 3;
        public static final int MPEG2LevelHP = 4;
        public static final int MPEG2LevelLL = 0;
        public static final int MPEG2LevelML = 1;
        public static final int MPEG2Profile422 = 2;
        public static final int MPEG2ProfileHigh = 5;
        public static final int MPEG2ProfileMain = 1;
        public static final int MPEG2ProfileSNR = 3;
        public static final int MPEG2ProfileSimple = 0;
        public static final int MPEG2ProfileSpatial = 4;
        public static final int MPEG4Level0 = 1;
        public static final int MPEG4Level0b = 2;
        public static final int MPEG4Level1 = 4;
        public static final int MPEG4Level2 = 8;
        public static final int MPEG4Level3 = 16;
        public static final int MPEG4Level3b = 24;
        public static final int MPEG4Level4 = 32;
        public static final int MPEG4Level4a = 64;
        public static final int MPEG4Level5 = 128;
        public static final int MPEG4Level6 = 256;
        public static final int MPEG4ProfileAdvancedCoding = 4096;
        public static final int MPEG4ProfileAdvancedCore = 8192;
        public static final int MPEG4ProfileAdvancedRealTime = 1024;
        public static final int MPEG4ProfileAdvancedScalable = 16384;
        public static final int MPEG4ProfileAdvancedSimple = 32768;
        public static final int MPEG4ProfileBasicAnimated = 256;
        public static final int MPEG4ProfileCore = 4;
        public static final int MPEG4ProfileCoreScalable = 2048;
        public static final int MPEG4ProfileHybrid = 512;
        public static final int MPEG4ProfileMain = 8;
        public static final int MPEG4ProfileNbit = 16;
        public static final int MPEG4ProfileScalableTexture = 32;
        public static final int MPEG4ProfileSimple = 1;
        public static final int MPEG4ProfileSimpleFBA = 128;
        public static final int MPEG4ProfileSimpleFace = 64;
        public static final int MPEG4ProfileSimpleScalable = 2;
        public static final int VP8Level_Version0 = 1;
        public static final int VP8Level_Version1 = 2;
        public static final int VP8Level_Version2 = 4;
        public static final int VP8Level_Version3 = 8;
        public static final int VP8ProfileMain = 1;
        public static final int VP9Level1 = 1;
        public static final int VP9Level11 = 2;
        public static final int VP9Level2 = 4;
        public static final int VP9Level21 = 8;
        public static final int VP9Level3 = 16;
        public static final int VP9Level31 = 32;
        public static final int VP9Level4 = 64;
        public static final int VP9Level41 = 128;
        public static final int VP9Level5 = 256;
        public static final int VP9Level51 = 512;
        public static final int VP9Level52 = 1024;
        public static final int VP9Level6 = 2048;
        public static final int VP9Level61 = 4096;
        public static final int VP9Level62 = 8192;
        public static final int VP9Profile0 = 1;
        public static final int VP9Profile1 = 2;
        public static final int VP9Profile2 = 4;
        public static final int VP9Profile2HDR = 4096;
        public static final int VP9Profile2HDR10Plus = 16384;
        public static final int VP9Profile3 = 8;
        public static final int VP9Profile3HDR = 8192;
        public static final int VP9Profile3HDR10Plus = 32768;
        public int level = 0;
        public int profile = 0;

        public CodecProfileLevel() {
        }

        public boolean equals(java.lang.Object o) {
            if (!(o instanceof CodecProfileLevel)) return false;
            CodecProfileLevel other = (CodecProfileLevel) o;
            return other.profile == profile && other.level == level;
        }

        public int hashCode() {
            return 31 * profile + level;
        }
    }

    public static final class EncoderCapabilities {
        public static final int BITRATE_MODE_CBR = 2;
        public static final int BITRATE_MODE_CQ = 0;
        public static final int BITRATE_MODE_VBR = 1;
        public EncoderCapabilities() {
        }
        public android.util.Range getQualityRange() { return new Range<Integer>(0, 100); }
        public android.util.Range getComplexityRange() { return new Range<Integer>(0, 10); }
        public boolean isBitrateModeSupported(int mode) { return mode >= 0 && mode <= 2; }
    }

    public static final class VideoCapabilities {
        private final Range<Integer> bitrateRange;
        private final int minWidth, maxWidth, minHeight, maxHeight;
        private final int widthAlignment, heightAlignment;
        private final Range<Double> frameRateRange;

        public VideoCapabilities() {
            this(new Range<Integer>(0, 120000000), 16, 4096, 16, 4096, 2, 2, new Range<Double>(0.0, 60.0));
        }

        public VideoCapabilities(Range<Integer> bitrateRange, int minWidth, int maxWidth,
                int minHeight, int maxHeight, int widthAlignment, int heightAlignment, Range<Double> frameRateRange) {
            this.bitrateRange = bitrateRange;
            this.minWidth = minWidth;
            this.maxWidth = maxWidth;
            this.minHeight = minHeight;
            this.maxHeight = maxHeight;
            this.widthAlignment = widthAlignment;
            this.heightAlignment = heightAlignment;
            this.frameRateRange = frameRateRange;
        }

        public android.util.Range getBitrateRange() { return bitrateRange; }
        public android.util.Range getSupportedWidths() { return new Range<Integer>(minWidth, maxWidth); }
        public android.util.Range getSupportedHeights() { return new Range<Integer>(minHeight, maxHeight); }
        public int getWidthAlignment() { return widthAlignment; }
        public int getHeightAlignment() { return heightAlignment; }
        public android.util.Range getSupportedFrameRates() { return frameRateRange; }
        public android.util.Range getSupportedWidthsFor(int height) { return new Range<Integer>(minWidth, maxWidth); }
        public android.util.Range getSupportedHeightsFor(int width) { return new Range<Integer>(minHeight, maxHeight); }
        public android.util.Range getSupportedFrameRatesFor(int width, int height) { return frameRateRange; }
        public android.util.Range getAchievableFrameRatesFor(int width, int height) { return frameRateRange; }
        public java.util.List getSupportedPerformancePoints() { return null; }

        public boolean areSizeAndRateSupported(int width, int height, double frameRate) {
            return isSizeSupported(width, height) && frameRate >= 0.0 && frameRate <= 60.0;
        }

        public boolean isSizeSupported(int width, int height) {
            return width >= minWidth && width <= maxWidth && height >= minHeight && height <= maxHeight
                    && (width % widthAlignment == 0) && (height % heightAlignment == 0);
        }

        public static final class PerformancePoint {
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint FHD_100 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint FHD_120 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint FHD_200 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint FHD_24 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint FHD_240 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint FHD_25 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint FHD_30 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint FHD_50 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint FHD_60 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint HD_100 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint HD_120 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint HD_200 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint HD_24 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint HD_240 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint HD_25 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint HD_30 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint HD_50 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint HD_60 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint SD_24 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint SD_25 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint SD_30 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint SD_48 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint SD_50 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint SD_60 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint UHD_100 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint UHD_120 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint UHD_200 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint UHD_24 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint UHD_240 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint UHD_25 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint UHD_30 = null;
            public static final android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint UHD_50 = null;
            public PerformancePoint() {}
            public PerformancePoint(int w, int h, int fr) {}
            public java.lang.String toString() { return "PerformancePoint"; }
            public int hashCode() { return 0; }
            public boolean covers(android.media.MediaFormat a0) { return false; }
            public boolean covers(android.media.MediaCodecInfo.VideoCapabilities.PerformancePoint a0) { return true; }
            public boolean equals(java.lang.Object a0) { return a0 instanceof PerformancePoint; }
        }
    }
}
