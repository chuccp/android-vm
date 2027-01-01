package android.graphics;

import java.io.ByteArrayOutputStream;
import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import android.content.res.Resources;
import android.util.TypedValue;

/**
 * Bitmap decoder backed by Android's NDK AImageDecoder.
 *
 * <p>Java owns the stream/options plumbing and the native side performs
 * PNG/JPEG/WebP/GIF decoding into an off-heap ARGB_8888 pixel buffer that is
 * adopted by {@link Bitmap} (aligned with ART native pixel storage).
 */
public class BitmapFactory {

    public static class Options {
        public Bitmap inBitmap;
        public int inSampleSize = 1;
        public boolean inJustDecodeBounds;
        public int outWidth;
        public int outHeight;
        public String outMimeType;
        public Bitmap.Config inPreferredConfig = Bitmap.Config.ARGB_8888;
        public ColorSpace inPreferredColorSpace;
        public Bitmap.Config outConfig;
        public ColorSpace outColorSpace;
        public boolean inDither;
        public int inDensity;
        public int inTargetDensity;
        public int inScreenDensity;
        public boolean inScaled;
        public boolean inMutable;
        public boolean inPremultiplied = true;
        public boolean inInputShareable;
        public boolean inPurgeable;
        public boolean inPreferQualityOverSpeed;
        public byte[] inTempStorage;
    }

    public BitmapFactory() {
    }

    private static native long nativeDecodePixels(byte[] data, int offset, int length,
            int sampleSize, boolean justBounds, int[] outInfo);

    public static Bitmap decodeByteArray(byte[] data, int offset, int length) {
        return decodeByteArray(data, offset, length, null);
    }

    public static Bitmap decodeByteArray(byte[] data, int offset, int length, Options opts) {
        if (data == null || offset < 0 || length < 0 || offset > data.length - length) {
            return null;
        }
        final int sample = opts == null || opts.inSampleSize <= 0 ? 1 : opts.inSampleSize;
        final boolean justBounds = opts != null && opts.inJustDecodeBounds;
        final int[] outInfo = new int[2];
        long pixels = nativeDecodePixels(data, offset, length, sample, justBounds, outInfo);
        if (opts != null) {
            opts.outWidth = outInfo[0];
            opts.outHeight = outInfo[1];
            opts.outMimeType = mimeOf(data, offset, length);
            if (outInfo[0] > 0 && outInfo[1] > 0) opts.outConfig = Bitmap.Config.ARGB_8888;
        }
        if (justBounds || pixels == 0 || outInfo[0] <= 0 || outInfo[1] <= 0) {
            if (pixels != 0) Bitmap.nativeFreeRaw(pixels);
            return null;
        }
        final int srcDensity = opts != null ? opts.inDensity : 0;
        final int tgtDensity = opts != null ? opts.inTargetDensity : 0;
        final boolean scaleDensity = opts != null && opts.inScaled
                && srcDensity != 0 && tgtDensity != 0 && srcDensity != tgtDensity;
        int nw = outInfo[0];
        int nh = outInfo[1];
        if (scaleDensity) {
            nw = densityScale(nw, srcDensity, tgtDensity);
            nh = densityScale(nh, srcDensity, tgtDensity);
        }
        if (opts != null && opts.inBitmap != null && nw == outInfo[0] && nh == outInfo[1]) {
            Bitmap reuse = opts.inBitmap;
            if (!reuse.mRecycled) {
                reuse.nativeAdoptOrCopy(pixels, nw * nh);
                reuse.mWidth = nw;
                reuse.mHeight = nh;
                reuse.mConfig = opts.inPreferredConfig != null ? opts.inPreferredConfig : reuse.mConfig;
                reuse.mHasAlpha = (reuse.mConfig != Bitmap.Config.RGB_565);
                reuse.mImmutable = false;
                reuse.mGeneration++;
                if (tgtDensity != 0) reuse.setDensity(tgtDensity);
                else if (srcDensity != 0) reuse.setDensity(srcDensity);
                return reuse;
            }
        }
        Bitmap bitmap = Bitmap.createFromNative(outInfo[0], outInfo[1],
                Bitmap.Config.ARGB_8888, pixels);
        bitmap.mHasAlpha = true;
        bitmap.mGeneration++;
        if (scaleDensity && (nw != outInfo[0] || nh != outInfo[1])) {
            Bitmap scaled = Bitmap.createScaledBitmap(bitmap, nw, nh, true);
            scaled.mHasAlpha = bitmap.mHasAlpha;
            scaled.mGeneration++;
            bitmap.recycle();
            bitmap = scaled;
        }
        if (tgtDensity != 0) bitmap.setDensity(tgtDensity);
        else if (srcDensity != 0) bitmap.setDensity(srcDensity);
        if (opts != null && !justBounds) {
            opts.outWidth = bitmap.mWidth;
            opts.outHeight = bitmap.mHeight;
        }
        return bitmap;
    }

    public static Bitmap decodeResource(Resources res, int id) {
        return decodeResource(res, id, null);
    }

    public static Bitmap decodeResource(Resources res, int id, Options opts) {
        if (res == null) return null;
        InputStream in = res.openRawResource(id);
        if (in == null) return null;
        try {
            return decodeStream(in, null, opts);
        } finally {
            try {
                in.close();
            } catch (IOException ignored) {
            }
        }
    }

    public static Bitmap decodeResourceStream(Resources res, TypedValue value, InputStream is,
            Rect outPadding, Options opts) {
        return decodeStream(is, outPadding, opts);
    }

    public static Bitmap decodeStream(InputStream is) {
        return decodeStream(is, null, null);
    }

    public static Bitmap decodeStream(InputStream is, Rect outPadding, Options opts) {
        if (is == null) return null;
        try {
            byte[] data = readAll(is);
            if (outPadding != null) outPadding.set(0, 0, 0, 0);
            return decodeByteArray(data, 0, data.length, opts);
        } catch (IOException e) {
            return null;
        }
    }

    public static Bitmap decodeFile(String pathName) {
        return decodeFile(pathName, null);
    }

    public static Bitmap decodeFile(String pathName, Options opts) {
        if (pathName == null) return null;
        FileInputStream in = null;
        try {
            in = new FileInputStream(pathName);
            byte[] data = readAll(in);
            Bitmap bm = decodeByteArray(data, 0, data.length, opts);
            return bm;
        } catch (IOException e) {
            return null;
        } finally {
            if (in != null) {
                try {
                    in.close();
                } catch (IOException ignored) {
                }
            }
        }
    }

    public static Bitmap decodeFileDescriptor(FileDescriptor fd) {
        return decodeFileDescriptor(fd, null, null);
    }

    public static Bitmap decodeFileDescriptor(FileDescriptor fd, Rect outPadding, Options opts) {
        if (fd == null) return null;
        try {
            FileInputStream in = new FileInputStream(fd);
            byte[] data = readAll(in);
            if (outPadding != null) outPadding.set(0, 0, 0, 0);
            return decodeByteArray(data, 0, data.length, opts);
        } catch (IOException e) {
            return null;
        }
    }

    private static byte[] readAll(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buf = new byte[8192];
        int n;
        while ((n = in.read(buf)) != -1) {
            if (n > 0) out.write(buf, 0, n);
        }
        return out.toByteArray();
    }

    private static int densityScale(int size, int srcDensity, int tgtDensity) {
        if (size == 0) return 0;
        long scaled = ((long) size * tgtDensity + (srcDensity >> 1)) / srcDensity;
        int result = (int) scaled;
        return result != 0 ? result : 1;
    }

    private static String mimeOf(byte[] data, int off, int len) {
        if (data == null || len < 4 || off < 0 || off > data.length - len) return null;
        int b0 = data[off] & 0xff;
        int b1 = data[off + 1] & 0xff;
        int b2 = data[off + 2] & 0xff;
        int b3 = data[off + 3] & 0xff;
        if (b0 == 0x89 && b1 == 0x50 && b2 == 0x4e && b3 == 0x47) return "image/png";
        if (b0 == 0xff && b1 == 0xd8) return "image/jpeg";
        if (b0 == 0x47 && b1 == 0x49 && b2 == 0x46) return "image/gif";
        if (b0 == 0x42 && b1 == 0x4d) return "image/bmp";
        if (len >= 12 && b0 == 0x52 && b1 == 0x49 && b2 == 0x46 && b3 == 0x46
                && data[off + 8] == 0x57 && data[off + 9] == 0x45
                && data[off + 10] == 0x42 && data[off + 11] == 0x50) {
            return "image/webp";
        }
        return null;
    }
}
