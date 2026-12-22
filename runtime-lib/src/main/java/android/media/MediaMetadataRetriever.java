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

    private final java.util.HashMap<Integer, String> mMetadata =
            new java.util.HashMap<Integer, String>();

    public MediaMetadataRetriever() {
    }

    public void setDataSource(java.lang.String a0) {
        mMetadata.clear();
        if (a0 == null) return;
        java.io.FileInputStream in = null;
        try {
            in = new java.io.FileInputStream(a0);
            parseStream(in, 0);
        } catch (Throwable ignored) {
        } finally {
            if (in != null) {
                try { in.close(); } catch (Throwable ignored) {}
            }
        }
    }

    public void setDataSource(java.lang.String a0, java.util.Map a1) {
        setDataSource(a0);
    }

    public void setDataSource(java.io.FileDescriptor a0, long a1, long a2) {
        mMetadata.clear();
        if (a0 == null) return;
        android.os.ParcelFileDescriptor pfd = null;
        java.io.FileInputStream in = null;
        try {
            pfd = android.os.ParcelFileDescriptor.dup(a0);
            in = new java.io.FileInputStream(pfd.getFileDescriptor());
            parseStream(in, a1);
        } catch (Throwable ignored) {
        } finally {
            if (in != null) {
                try { in.close(); } catch (Throwable ignored) {}
            }
            if (pfd != null) {
                try { pfd.close(); } catch (Throwable ignored) {}
            }
        }
    }

    public void setDataSource(java.io.FileDescriptor a0) {
        setDataSource(a0, 0, -1);
    }

    public void setDataSource(android.content.Context a0, android.net.Uri a1) {
        if (a1 == null) return;
        String path = a1.getPath();
        if (path != null) setDataSource(path);
    }

    public void setDataSource(android.media.MediaDataSource a0) {
        mMetadata.clear();
    }

    public java.lang.String extractMetadata(int a0) {
        return mMetadata.get(a0);
    }

    private static int be16(byte[] b, int off) {
        return ((b[off] & 0xff) << 8) | (b[off + 1] & 0xff);
    }

    private static int be32(byte[] b, int off) {
        return ((b[off] & 0xff) << 24) | ((b[off + 1] & 0xff) << 16)
                | ((b[off + 2] & 0xff) << 8) | (b[off + 3] & 0xff);
    }

    private static long be64(byte[] b, int off) {
        return ((long) be32(b, off) << 32) | (be32(b, off + 4) & 0xffffffffL);
    }

    private static boolean typeIs(byte[] b, int off, String t) {
        return b[off] == t.charAt(0) && b[off + 1] == t.charAt(1)
                && b[off + 2] == t.charAt(2) && b[off + 3] == t.charAt(3);
    }

    private void parseStream(java.io.FileInputStream in, long offset) throws java.io.IOException {
        long skip = offset;
        while (skip > 0) {
            long n = in.skip(skip);
            if (n <= 0) break;
            skip -= n;
        }
        byte[] hdr = new byte[16];
        while (true) {
            int got = readFully(in, hdr, 0, 8);
            if (got < 8) break;
            long size = be32(hdr, 0) & 0xffffffffL;
            int headerLen = 8;
            if (size == 1) {
                if (readFully(in, hdr, 8, 8) < 8) break;
                size = be64(hdr, 8);
                headerLen = 16;
            } else if (size == 0) {
                break;
            }
            if (size < headerLen) break;
            long payloadLen = size - headerLen;
            if (typeIs(hdr, 4, "moov")) {
                if (payloadLen <= 0 || payloadLen > 32L * 1024 * 1024) break;
                byte[] moov = new byte[(int) payloadLen];
                if (readFully(in, moov, 0, moov.length) < moov.length) break;
                parseMoov(moov);
                break;
            }
            long toSkip = payloadLen;
            while (toSkip > 0) {
                long n = in.skip(toSkip);
                if (n <= 0) return;
                toSkip -= n;
            }
        }
    }

    private static int readFully(java.io.InputStream in, byte[] b, int off, int len)
            throws java.io.IOException {
        int total = 0;
        while (total < len) {
            int n = in.read(b, off + total, len - total);
            if (n <= 0) break;
            total += n;
        }
        return total;
    }

    private void parseMoov(byte[] d) {
        int p = 0;
        boolean sawVideo = false;
        while (p + 8 <= d.length) {
            long size = be32(d, p) & 0xffffffffL;
            int headerLen = 8;
            if (size == 1) {
                if (p + 16 > d.length) break;
                size = be64(d, p + 8);
                headerLen = 16;
            } else if (size == 0) {
                size = d.length - p;
            }
            if (size < headerLen || p + size > d.length) break;
            int q = p + headerLen;
            int end = p + (int) size;
            if (typeIs(d, p + 4, "mvhd") && q + 20 <= end) {
                int version = d[q] & 0xff;
                long timescale;
                long duration;
                if (version == 1) {
                    if (q + 32 > end) { p = end; continue; }
                    timescale = be32(d, q + 20) & 0xffffffffL;
                    duration = be64(d, q + 24);
                } else {
                    timescale = be32(d, q + 12) & 0xffffffffL;
                    duration = be32(d, q + 16) & 0xffffffffL;
                }
                if (timescale > 0) {
                    mMetadata.put(9, Long.toString(duration * 1000L / timescale));
                }
            } else if (typeIs(d, p + 4, "trak")) {
                int[] wh = new int[2];
                int[] rot = new int[1];
                if (findTkhd(d, q, end, wh, rot) && wh[0] > 0 && wh[1] > 0 && !sawVideo) {
                    sawVideo = true;
                    mMetadata.put(18, Integer.toString(wh[0]));
                    mMetadata.put(19, Integer.toString(wh[1]));
                    mMetadata.put(24, Integer.toString(rot[0]));
                }
            }
            p = end;
        }
        if (sawVideo) mMetadata.put(17, "yes");
    }

    private static boolean findTkhd(byte[] d, int start, int end, int[] wh, int[] rot) {
        int p = start;
        while (p + 8 <= end) {
            long size = be32(d, p) & 0xffffffffL;
            int headerLen = 8;
            if (size == 1) {
                if (p + 16 > end) return false;
                size = be64(d, p + 8);
                headerLen = 16;
            } else if (size == 0) {
                size = end - p;
            }
            if (size < headerLen || p + size > end) return false;
            int q = p + headerLen;
            int boxEnd = p + (int) size;
            if (typeIs(d, p + 4, "tkhd")) {
                int version = d[q] & 0xff;
                int base = q + (version == 1 ? 88 : 76);
                if (base + 8 > boxEnd) return false;
                // matrix 位于 width 前 36 字节。
                int m = base - 36;
                long a = be32(d, m);
                long b = be32(d, m + 4);
                long c = be32(d, m + 12);
                long dd = be32(d, m + 16);
                if (a == 0 && dd == 0 && b != 0 && c != 0) {
                    rot[0] = ((b > 0) != (c < 0)) ? 90 : 270;
                } else if (a < 0 && dd < 0) {
                    rot[0] = 180;
                } else {
                    rot[0] = 0;
                }
                int w = be32(d, base);
                int h = be32(d, base + 4);
                wh[0] = w >>> 16;
                wh[1] = h >>> 16;
                return true;
            }
            p = boxEnd;
        }
        return false;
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
        mMetadata.clear();
    }

    public void release() {
        mMetadata.clear();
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
