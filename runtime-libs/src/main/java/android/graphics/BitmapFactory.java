package android.graphics;

import java.io.File;
import java.io.FileDescriptor;
import java.io.InputStream;

/**
 * 位图解码（AOSP android.graphics.BitmapFactory；§31.7 C 档 lib 骨架）。
 * 真解码后置：返回 1×1 语义占位（调用方可测宽高/像素；缺口显式记录在报告）。
 */
public class BitmapFactory {

    public static class Options {
        public Bitmap.Config inPreferredConfig = Bitmap.Config.ARGB_8888;
        public boolean inJustDecodeBounds;
        public int inSampleSize = 1;
        public boolean inScaled = true;
        public boolean inDither;
        public boolean inPremultiplied = true;
        public boolean inMutable;
        public byte[] inTempStorage;
        public Bitmap inBitmap;
        public int inDensity;
        public int inTargetDensity;
        public ColorSpace inPreferredColorSpace;
        public int outWidth;
        public int outHeight;
        public String outMimeType;
        public ColorSpace outColorSpace;
        public Bitmap.Config outConfig;
    }

    public static Bitmap decodeByteArray(byte[] data, int offset, int length) {
        return encoded(data, offset, length, null);
    }

    public static Bitmap decodeByteArray(byte[] data, int offset, int length, Options opts) {
        return encoded(data, offset, length, opts);
    }

    public static Bitmap decodeFile(String pathName) {
        return decodeFile(pathName, null);
    }

    public static Bitmap decodeFile(String pathName, Options opts) {
        if (pathName == null) return placeholder();
        try {
            java.io.FileInputStream in = new java.io.FileInputStream(pathName);
            try {
                return decodeStream(in, null, opts);
            } finally {
                in.close();
            }
        } catch (Exception ignored) {
            return placeholder();
        }
    }

    public static Bitmap decodeStream(InputStream is) {
        return decodeStream(is, null, null);
    }

    public static Bitmap decodeStream(InputStream is, Rect outPadding, Options opts) {
        if (is == null) return placeholder();
        try {
            java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = is.read(buf)) >= 0) {
                if (n > 0) out.write(buf, 0, n);
            }
            byte[] data = out.toByteArray();
            return encoded(data, 0, data.length, opts);
        } catch (Exception ignored) {
            return placeholder();
        }
    }

    public static Bitmap decodeFileDescriptor(FileDescriptor fd) {
        return placeholder();
    }

    public static Bitmap decodeFileDescriptor(FileDescriptor fd, Rect outPadding, Options opts) {
        return placeholder();
    }

    public static Bitmap decodeResource(android.content.res.Resources res, int id) {
        return placeholder();
    }

    public static Bitmap decodeResource(android.content.res.Resources res, int id, Options opts) {
        return placeholder();
    }

    public static Bitmap decodeResourceStream(android.content.res.Resources res,
                                              android.util.TypedValue value,
                                              InputStream is, Rect pad, Options opts) {
        return placeholder();
    }

    private static Bitmap placeholder() {
        return Bitmap.createBitmap(1, 1, Bitmap.Config.ARGB_8888);
    }

    private static Bitmap encoded(byte[] data, int offset, int length, Options opts) {
        if (data == null || offset < 0 || length <= 0 || offset + length > data.length) {
            return placeholder();
        }
        byte[] copy = new byte[length];
        System.arraycopy(data, offset, copy, 0, length);
        int[] size = imageSize(copy);
        Bitmap bitmap = Bitmap.createBitmap(size[0], size[1], Bitmap.Config.ARGB_8888);
        bitmap.setEncodedBytes(copy);
        if (opts != null) {
            opts.outWidth = size[0];
            opts.outHeight = size[1];
            opts.outMimeType = png(copy) ? "image/png" : "image/jpeg";
        }
        return bitmap;
    }

    private static boolean png(byte[] data) {
        return data.length >= 8 && (data[0] & 0xff) == 0x89 && data[1] == 'P'
                && data[2] == 'N' && data[3] == 'G';
    }

    private static int[] imageSize(byte[] data) {
        if (png(data) && data.length >= 24) {
            int w = ((data[16] & 0xff) << 24) | ((data[17] & 0xff) << 16)
                    | ((data[18] & 0xff) << 8) | (data[19] & 0xff);
            int h = ((data[20] & 0xff) << 24) | ((data[21] & 0xff) << 16)
                    | ((data[22] & 0xff) << 8) | (data[23] & 0xff);
            if (w > 0 && h > 0) return new int[]{w, h};
        }
        if (data.length >= 4 && (data[0] & 0xff) == 0xff && (data[1] & 0xff) == 0xd8) {
            int i = 2;
            while (i + 9 < data.length) {
                if ((data[i] & 0xff) != 0xff) {
                    i++;
                    continue;
                }
                int marker = data[i + 1] & 0xff;
                int len = ((data[i + 2] & 0xff) << 8) | (data[i + 3] & 0xff);
                if (marker >= 0xc0 && marker <= 0xc3 && i + 8 < data.length) {
                    int h = ((data[i + 5] & 0xff) << 8) | (data[i + 6] & 0xff);
                    int w = ((data[i + 7] & 0xff) << 8) | (data[i + 8] & 0xff);
                    if (w > 0 && h > 0) return new int[]{w, h};
                }
                if (len < 2) break;
                i += len + 2;
            }
        }
        return new int[]{1, 1};
    }
}
