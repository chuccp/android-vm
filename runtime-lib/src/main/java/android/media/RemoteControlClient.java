package android.media;

/**
 * Guest 侧 android.media.RemoteControlClient（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class RemoteControlClient {

    public static final int FLAG_KEY_MEDIA_FAST_FORWARD = 64;
    public static final int FLAG_KEY_MEDIA_NEXT = 128;
    public static final int FLAG_KEY_MEDIA_PAUSE = 16;
    public static final int FLAG_KEY_MEDIA_PLAY = 4;
    public static final int FLAG_KEY_MEDIA_PLAY_PAUSE = 8;
    public static final int FLAG_KEY_MEDIA_POSITION_UPDATE = 256;
    public static final int FLAG_KEY_MEDIA_PREVIOUS = 1;
    public static final int FLAG_KEY_MEDIA_RATING = 512;
    public static final int FLAG_KEY_MEDIA_REWIND = 2;
    public static final int FLAG_KEY_MEDIA_STOP = 32;
    public static final int PLAYSTATE_BUFFERING = 8;
    public static final int PLAYSTATE_ERROR = 9;
    public static final int PLAYSTATE_FAST_FORWARDING = 4;
    public static final int PLAYSTATE_PAUSED = 2;
    public static final int PLAYSTATE_PLAYING = 3;
    public static final int PLAYSTATE_REWINDING = 5;
    public static final int PLAYSTATE_SKIPPING_BACKWARDS = 7;
    public static final int PLAYSTATE_SKIPPING_FORWARDS = 6;
    public static final int PLAYSTATE_STOPPED = 1;

    public RemoteControlClient() {
    }

    public RemoteControlClient(android.app.PendingIntent a0) {
    }

    public RemoteControlClient(android.app.PendingIntent a0, android.os.Looper a1) {
    }

    public android.media.session.MediaSession getMediaSession() {
        return null;
    }

    public android.media.RemoteControlClient.MetadataEditor editMetadata(boolean a0) {
        return null;
    }

    public void setPlaybackState(int a0) {
    }

    public void setPlaybackState(int a0, long a1, float a2) {
    }

    public void setTransportControlFlags(int a0) {
    }

    public void setMetadataUpdateListener(android.media.RemoteControlClient.OnMetadataUpdateListener a0) {
    }

    public void setPlaybackPositionUpdateListener(android.media.RemoteControlClient.OnPlaybackPositionUpdateListener a0) {
    }

    public void setOnGetPlaybackPositionListener(android.media.RemoteControlClient.OnGetPlaybackPositionListener a0) {
    }

    public class MetadataEditor extends android.media.MediaMetadataEditor {

        public static final int BITMAP_KEY_ARTWORK = 100;

        public MetadataEditor() {
        }

        public MetadataEditor(android.media.RemoteControlClient a0) {
        }

        public java.lang.Object clone() {
            return null;
        }

        public android.media.RemoteControlClient.MetadataEditor putString(int a0, java.lang.String a1) {
            return null;
        }

        public android.media.RemoteControlClient.MetadataEditor putLong(int a0, long a1) {
            return null;
        }

        public android.media.RemoteControlClient.MetadataEditor putBitmap(int a0, android.graphics.Bitmap a1) {
            return null;
        }

        public android.media.RemoteControlClient.MetadataEditor putObject(int a0, java.lang.Object a1) {
            return null;
        }

        public void clear() {
        }

        public void apply() {
        }
    }

    public interface OnGetPlaybackPositionListener {

        default long onGetPlaybackPosition() {
            return 0L;
        }
    }

    public interface OnMetadataUpdateListener {

        default void onMetadataUpdate(int a0, java.lang.Object a1) {
        }
    }

    public interface OnPlaybackPositionUpdateListener {

        default void onPlaybackPositionUpdate(long a0) {
        }
    }
}
