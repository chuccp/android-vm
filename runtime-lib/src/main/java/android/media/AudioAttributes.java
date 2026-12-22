package android.media;

/** Guest 侧 android.media.AudioAttributes（真实字段 + Builder 语义）。 */
public final class AudioAttributes implements android.os.Parcelable {

    public static final int ALLOW_CAPTURE_BY_ALL = 1;
    public static final int ALLOW_CAPTURE_BY_NONE = 3;
    public static final int ALLOW_CAPTURE_BY_SYSTEM = 2;
    public static final int CONTENT_TYPE_MOVIE = 3;
    public static final int CONTENT_TYPE_MUSIC = 2;
    public static final int CONTENT_TYPE_SONIFICATION = 4;
    public static final int CONTENT_TYPE_SPEECH = 1;
    public static final int CONTENT_TYPE_UNKNOWN = 0;
    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int FLAG_AUDIBILITY_ENFORCED = 1;
    public static final int FLAG_HW_AV_SYNC = 16;
    public static final int FLAG_LOW_LATENCY = 256;
    public static final int SPATIALIZATION_BEHAVIOR_AUTO = 0;
    public static final int SPATIALIZATION_BEHAVIOR_NEVER = 1;
    public static final int USAGE_ALARM = 4;
    public static final int USAGE_ASSISTANCE_ACCESSIBILITY = 11;
    public static final int USAGE_ASSISTANCE_NAVIGATION_GUIDANCE = 12;
    public static final int USAGE_ASSISTANCE_SONIFICATION = 13;
    public static final int USAGE_ASSISTANT = 16;
    public static final int USAGE_GAME = 14;
    public static final int USAGE_MEDIA = 1;
    public static final int USAGE_NOTIFICATION = 5;
    public static final int USAGE_NOTIFICATION_COMMUNICATION_DELAYED = 9;
    public static final int USAGE_NOTIFICATION_COMMUNICATION_INSTANT = 8;
    public static final int USAGE_NOTIFICATION_COMMUNICATION_REQUEST = 7;
    public static final int USAGE_NOTIFICATION_EVENT = 10;
    public static final int USAGE_NOTIFICATION_RINGTONE = 6;
    public static final int USAGE_UNKNOWN = 0;
    public static final int USAGE_VOICE_COMMUNICATION = 2;
    public static final int USAGE_VOICE_COMMUNICATION_SIGNALLING = 3;

    private final int contentType;
    private final int usage;
    private final int flags;
    private final int allowedCapturePolicy;
    private final boolean hapticChannelsMuted;
    private final boolean contentSpatialized;
    private final int spatializationBehavior;

    public AudioAttributes() {
        this(0, 0, 0, ALLOW_CAPTURE_BY_ALL, false, false, 0);
    }

    private AudioAttributes(int contentType, int usage, int flags, int allowedCapturePolicy,
            boolean hapticChannelsMuted, boolean contentSpatialized, int spatializationBehavior) {
        this.contentType = contentType;
        this.usage = usage;
        this.flags = flags;
        this.allowedCapturePolicy = allowedCapturePolicy;
        this.hapticChannelsMuted = hapticChannelsMuted;
        this.contentSpatialized = contentSpatialized;
        this.spatializationBehavior = spatializationBehavior;
    }

    public int getContentType() { return contentType; }
    public int getUsage() { return usage; }
    public int getFlags() { return flags; }
    public boolean areHapticChannelsMuted() { return hapticChannelsMuted; }
    public boolean isContentSpatialized() { return contentSpatialized; }
    public int getSpatializationBehavior() { return spatializationBehavior; }
    public int getAllowedCapturePolicy() { return allowedCapturePolicy; }
    public int describeContents() { return 0; }
    public void writeToParcel(android.os.Parcel dest, int flags) {}
    public boolean equals(java.lang.Object o) {
        if (!(o instanceof AudioAttributes)) return false;
        AudioAttributes a = (AudioAttributes) o;
        return a.contentType == contentType && a.usage == usage && a.flags == flags;
    }
    public int hashCode() { return ((usage * 31 + contentType) * 31) + flags; }
    public java.lang.String toString() { return "AudioAttributes{usage=" + usage + ",content=" + contentType + "}"; }
    public int getVolumeControlStream() { return 3; }

    public static class Builder {
        private int contentType = CONTENT_TYPE_UNKNOWN;
        private int usage = USAGE_UNKNOWN;
        private int flags = 0;
        private int allowedCapturePolicy = ALLOW_CAPTURE_BY_ALL;
        private boolean hapticChannelsMuted = false;
        private boolean contentSpatialized = false;
        private int spatializationBehavior = SPATIALIZATION_BEHAVIOR_AUTO;

        public Builder() {}
        public Builder(android.media.AudioAttributes base) {
            if (base != null) {
                contentType = base.contentType;
                usage = base.usage;
                flags = base.flags;
                allowedCapturePolicy = base.allowedCapturePolicy;
                hapticChannelsMuted = base.hapticChannelsMuted;
                contentSpatialized = base.contentSpatialized;
                spatializationBehavior = base.spatializationBehavior;
            }
        }
        public android.media.AudioAttributes build() {
            return new AudioAttributes(contentType, usage, flags, allowedCapturePolicy,
                    hapticChannelsMuted, contentSpatialized, spatializationBehavior);
        }
        public android.media.AudioAttributes.Builder setUsage(int value) { usage = value; return this; }
        public android.media.AudioAttributes.Builder setContentType(int value) { contentType = value; return this; }
        public android.media.AudioAttributes.Builder setFlags(int value) { flags = value; return this; }
        public android.media.AudioAttributes.Builder setAllowedCapturePolicy(int value) { allowedCapturePolicy = value; return this; }
        public android.media.AudioAttributes.Builder setIsContentSpatialized(boolean value) { contentSpatialized = value; return this; }
        public android.media.AudioAttributes.Builder setSpatializationBehavior(int value) { spatializationBehavior = value; return this; }
        public android.media.AudioAttributes.Builder setLegacyStreamType(int streamType) { return this; }
        public android.media.AudioAttributes.Builder setHapticChannelsMuted(boolean value) { hapticChannelsMuted = value; return this; }
    }
}
