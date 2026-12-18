package android.media;

/**
 * Guest 侧 android.media.MediaMetadataRetriever（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class MediaMetadataRetriever implements java.lang.AutoCloseable {

    public static final int METADATA_KEY_ALBUM = 1;
    public static final int METADATA_KEY_ALBUMARTIST = 13;
    public static final int METADATA_KEY_ARTIST = 2;
    public static final int METADATA_KEY_AUTHOR = 3;
    public static final int METADATA_KEY_BITRATE = 20;
    public static final int METADATA_KEY_BITS_PER_SAMPLE = 39;
    public static final int METADATA_KEY_CAPTURE_FRAMERATE = 25;
    public static final int METADATA_KEY_CD_TRACK_NUMBER = 0;
    public static final int METADATA_KEY_COLOR_RANGE = 37;
    public static final int METADATA_KEY_COLOR_STANDARD = 35;
    public static final int METADATA_KEY_COLOR_TRANSFER = 36;
    public static final int METADATA_KEY_COMPILATION = 15;
    public static final int METADATA_KEY_COMPOSER = 4;
    public static final int METADATA_KEY_DATE = 5;
    public static final int METADATA_KEY_DISC_NUMBER = 14;
    public static final int METADATA_KEY_DURATION = 9;
    public static final int METADATA_KEY_EXIF_LENGTH = 34;
    public static final int METADATA_KEY_EXIF_OFFSET = 33;
    public static final int METADATA_KEY_GENRE = 6;
    public static final int METADATA_KEY_HAS_AUDIO = 16;
    public static final int METADATA_KEY_HAS_IMAGE = 26;
    public static final int METADATA_KEY_HAS_VIDEO = 17;
    public static final int METADATA_KEY_IMAGE_COUNT = 27;
    public static final int METADATA_KEY_IMAGE_HEIGHT = 30;
    public static final int METADATA_KEY_IMAGE_PRIMARY = 28;
    public static final int METADATA_KEY_IMAGE_ROTATION = 31;
    public static final int METADATA_KEY_IMAGE_WIDTH = 29;
    public static final int METADATA_KEY_LOCATION = 23;
    public static final int METADATA_KEY_MIMETYPE = 12;
    public static final int METADATA_KEY_NUM_TRACKS = 10;
    public static final int METADATA_KEY_SAMPLERATE = 38;
    public static final int METADATA_KEY_TITLE = 7;
    public static final int METADATA_KEY_VIDEO_FRAME_COUNT = 32;
    public static final int METADATA_KEY_VIDEO_HEIGHT = 19;
    public static final int METADATA_KEY_VIDEO_ROTATION = 24;
    public static final int METADATA_KEY_VIDEO_WIDTH = 18;
    public static final int METADATA_KEY_WRITER = 11;
    public static final int METADATA_KEY_XMP_LENGTH = 42;
    public static final int METADATA_KEY_XMP_OFFSET = 41;
    public static final int METADATA_KEY_YEAR = 8;
    public static final int OPTION_CLOSEST = 3;
    public static final int OPTION_CLOSEST_SYNC = 2;
    public static final int OPTION_NEXT_SYNC = 1;
    public static final int OPTION_PREVIOUS_SYNC = 0;

    public MediaMetadataRetriever() {
    }

    public void setDataSource(java.lang.String a0) {
    }

    public void setDataSource(java.lang.String a0, java.util.Map a1) {
    }

    public void setDataSource(java.io.FileDescriptor a0, long a1, long a2) {
    }

    public void setDataSource(java.io.FileDescriptor a0) {
    }

    public void setDataSource(android.content.Context a0, android.net.Uri a1) {
    }

    public void setDataSource(android.media.MediaDataSource a0) {
    }

    public java.lang.String extractMetadata(int a0) {
        return null;
    }

    public android.graphics.Bitmap getFrameAtTime(long a0, int a1) {
        return null;
    }

    public android.graphics.Bitmap getFrameAtTime(long a0, int a1, android.media.MediaMetadataRetriever.BitmapParams a2) {
        return null;
    }

    public android.graphics.Bitmap getScaledFrameAtTime(long a0, int a1, int a2, int a3) {
        return null;
    }

    public android.graphics.Bitmap getScaledFrameAtTime(long a0, int a1, int a2, int a3, android.media.MediaMetadataRetriever.BitmapParams a4) {
        return null;
    }

    public android.graphics.Bitmap getFrameAtTime(long a0) {
        return null;
    }

    public android.graphics.Bitmap getFrameAtTime() {
        return null;
    }

    public android.graphics.Bitmap getFrameAtIndex(int a0, android.media.MediaMetadataRetriever.BitmapParams a1) {
        return null;
    }

    public android.graphics.Bitmap getFrameAtIndex(int a0) {
        return null;
    }

    public java.util.List getFramesAtIndex(int a0, int a1, android.media.MediaMetadataRetriever.BitmapParams a2) {
        return null;
    }

    public java.util.List getFramesAtIndex(int a0, int a1) {
        return null;
    }

    public android.graphics.Bitmap getImageAtIndex(int a0, android.media.MediaMetadataRetriever.BitmapParams a1) {
        return null;
    }

    public android.graphics.Bitmap getImageAtIndex(int a0) {
        return null;
    }

    public android.graphics.Bitmap getPrimaryImage(android.media.MediaMetadataRetriever.BitmapParams a0) {
        return null;
    }

    public android.graphics.Bitmap getPrimaryImage() {
        return null;
    }

    public byte[] getEmbeddedPicture() {
        return null;
    }

    public void close() {
    }

    public void release() {
    }

    public void finalize() {
    }

    public final class BitmapParams {

        public BitmapParams() {
        }

        public void setPreferredConfig(android.graphics.Bitmap.Config a0) {
        }

        public android.graphics.Bitmap.Config getPreferredConfig() {
            return null;
        }

        public android.graphics.Bitmap.Config getActualConfig() {
            return null;
        }
    }
}
