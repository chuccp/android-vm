package android.media;

/** Guest 侧 android.media.MediaCodecList（提供 VM 软件解码器能力表）。 */
public final class MediaCodecList {
    public static final int ALL_CODECS = 1;
    public static final int REGULAR_CODECS = 0;

    private static MediaCodecInfo[] sCodecInfos;

    public MediaCodecList() {
    }

    public MediaCodecList(int mode) {
    }

    private static synchronized MediaCodecInfo[] buildCodecInfos() {
        if (sCodecInfos != null) return sCodecInfos;
        MediaCodecInfo.CodecProfileLevel[] avcLevels = new MediaCodecInfo.CodecProfileLevel[3 * 8];
        int[] avcProfiles = new int[] {
            MediaCodecInfo.CodecProfileLevel.AVCProfileBaseline,
            MediaCodecInfo.CodecProfileLevel.AVCProfileMain,
            MediaCodecInfo.CodecProfileLevel.AVCProfileHigh
        };
        int[] avcLv = new int[] {
            MediaCodecInfo.CodecProfileLevel.AVCLevel31,
            MediaCodecInfo.CodecProfileLevel.AVCLevel32,
            MediaCodecInfo.CodecProfileLevel.AVCLevel4,
            MediaCodecInfo.CodecProfileLevel.AVCLevel41,
            MediaCodecInfo.CodecProfileLevel.AVCLevel42,
            MediaCodecInfo.CodecProfileLevel.AVCLevel5,
            MediaCodecInfo.CodecProfileLevel.AVCLevel51,
            MediaCodecInfo.CodecProfileLevel.AVCLevel52
        };
        int n = 0;
        for (int i = 0; i < avcProfiles.length; i++) {
            for (int j = 0; j < avcLv.length; j++) {
                MediaCodecInfo.CodecProfileLevel pl = new MediaCodecInfo.CodecProfileLevel();
                pl.profile = avcProfiles[i];
                pl.level = avcLv[j];
                avcLevels[n++] = pl;
            }
        }
        MediaCodecInfo.CodecCapabilities avcCaps = new MediaCodecInfo.CodecCapabilities(
                MediaFormat.MIMETYPE_VIDEO_AVC,
                new int[] {
                    MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface,
                    MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible
                },
                avcLevels,
                null,
                new MediaCodecInfo.VideoCapabilities(
                        new android.util.Range<Integer>(0, 120000000),
                        16, 4096, 16, 4096, 2, 2,
                        new android.util.Range<Double>(0.0, 60.0)));
        MediaCodecInfo avc = new MediaCodecInfo(
                "c2.android.avc.decoder",
                new String[] { MediaFormat.MIMETYPE_VIDEO_AVC },
                avcCaps);

        MediaCodecInfo.CodecProfileLevel[] hevcLevels = new MediaCodecInfo.CodecProfileLevel[2 * 5];
        int[] hevcProfiles = new int[] {
            MediaCodecInfo.CodecProfileLevel.HEVCProfileMain,
            MediaCodecInfo.CodecProfileLevel.HEVCProfileMain10
        };
        int[] hevcLv = new int[] {
            MediaCodecInfo.CodecProfileLevel.HEVCMainTierLevel31,
            MediaCodecInfo.CodecProfileLevel.HEVCMainTierLevel4,
            MediaCodecInfo.CodecProfileLevel.HEVCMainTierLevel41,
            MediaCodecInfo.CodecProfileLevel.HEVCMainTierLevel5,
            MediaCodecInfo.CodecProfileLevel.HEVCMainTierLevel51
        };
        n = 0;
        for (int i = 0; i < hevcProfiles.length; i++) {
            for (int j = 0; j < hevcLv.length; j++) {
                MediaCodecInfo.CodecProfileLevel pl = new MediaCodecInfo.CodecProfileLevel();
                pl.profile = hevcProfiles[i];
                pl.level = hevcLv[j];
                hevcLevels[n++] = pl;
            }
        }
        MediaCodecInfo.CodecCapabilities hevcCaps = new MediaCodecInfo.CodecCapabilities(
                MediaFormat.MIMETYPE_VIDEO_HEVC,
                new int[] {
                    MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface,
                    MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible
                },
                hevcLevels,
                null,
                new MediaCodecInfo.VideoCapabilities(
                        new android.util.Range<Integer>(0, 120000000),
                        16, 4096, 16, 4096, 2, 2,
                        new android.util.Range<Double>(0.0, 60.0)));
        MediaCodecInfo hevc = new MediaCodecInfo(
                "c2.android.hevc.decoder",
                new String[] { MediaFormat.MIMETYPE_VIDEO_HEVC },
                hevcCaps);

        MediaCodecInfo.CodecProfileLevel[] aacLevels = new MediaCodecInfo.CodecProfileLevel[1];
        MediaCodecInfo.CodecProfileLevel aacPl = new MediaCodecInfo.CodecProfileLevel();
        aacPl.profile = MediaCodecInfo.CodecProfileLevel.AACObjectLC;
        aacPl.level = 0;
        aacLevels[0] = aacPl;
        MediaCodecInfo.CodecCapabilities aacCaps = new MediaCodecInfo.CodecCapabilities(
                MediaFormat.MIMETYPE_AUDIO_AAC,
                null,
                aacLevels,
                new MediaCodecInfo.AudioCapabilities(
                        new android.util.Range<Integer>(0, 512000),
                        new int[] { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 },
                        2),
                null);
        MediaCodecInfo aac = new MediaCodecInfo(
                "c2.android.aac.decoder",
                new String[] { MediaFormat.MIMETYPE_AUDIO_AAC },
                aacCaps);

        sCodecInfos = new MediaCodecInfo[] { avc, hevc, aac };
        return sCodecInfos;
    }

    public static int getCodecCount() {
        return buildCodecInfos().length;
    }

    public static android.media.MediaCodecInfo getCodecInfoAt(int index) {
        MediaCodecInfo[] infos = buildCodecInfos();
        if (index < 0 || index >= infos.length) throw new IllegalArgumentException("codec index");
        return infos[index];
    }

    public android.media.MediaCodecInfo[] getCodecInfos() {
        return buildCodecInfos();
    }

    public java.lang.String findDecoderForFormat(android.media.MediaFormat format) {
        return findCodecForFormat(format, false);
    }

    public java.lang.String findEncoderForFormat(android.media.MediaFormat format) {
        return findCodecForFormat(format, true);
    }

    private static String findCodecForFormat(MediaFormat format, boolean encoder) {
        if (format == null) return null;
        String mime = format.getString(MediaFormat.KEY_MIME);
        if (mime == null) return null;
        MediaCodecInfo[] infos = buildCodecInfos();
        for (int i = 0; i < infos.length; i++) {
            MediaCodecInfo info = infos[i];
            if (info.isEncoder() != encoder) continue;
            String[] types = info.getSupportedTypes();
            if (types == null) continue;
            boolean mimeOk = false;
            for (int j = 0; j < types.length; j++) {
                if (mime.equals(types[j])) { mimeOk = true; break; }
            }
            if (!mimeOk) continue;
            MediaCodecInfo.CodecCapabilities caps = info.getCapabilitiesForType(mime);
            if (caps != null && caps.isFormatSupported(format)) return info.getName();
        }
        return null;
    }

    static MediaCodecInfo findCodecByName(String name) {
        if (name == null) return null;
        MediaCodecInfo[] infos = buildCodecInfos();
        for (int i = 0; i < infos.length; i++) {
            if (name.equals(infos[i].getName())) return infos[i];
        }
        return null;
    }
}
