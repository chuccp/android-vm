package com.nestvm.host.scene.paint;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;

import com.nestvm.host.scene.model.SceneResource;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * Decodes scene image resources into host bitmaps.
 *
 * <p>Raw pixels (resource kind 2) are transferred as ARGB ints packed in
 * little-endian byte order (memory bytes B,G,R,A), matching guest
 * {@code Bitmap.getPixels()} semantics. Host {@link Bitmap} uses RGBA byte
 * order internally, so pixels go through {@link Bitmap#setPixels}, which takes
 * ARGB ints and handles the conversion; copying the raw bytes directly into
 * the bitmap would swap the red and blue channels.
 */
public final class SceneBitmapCodec {
    // 网络图/头像大量走 raw 像素解码：每次 new int[] 会制造数 MB 的大对象，
    // 把宿主 ART large-object space 与 Bitmap malloc 峰值推高几十 MB。
    // 复用一块有上限的 scratch（> 6MB 的极少数大图仍单独分配，避免常驻过大）。
    private static final int SCRATCH_MAX_PIXELS = 1_500_000;
    private static final Object SCRATCH_LOCK = new Object();
    private static int[] sScratch = new int[0];

    public static Bitmap decodeArgbInts(ByteBuffer in, int width, int height,
                                        int count) {
        Bitmap bitmap = Bitmap.createBitmap(width, height,
                Bitmap.Config.ARGB_8888);
        if (count <= SCRATCH_MAX_PIXELS) {
            synchronized (SCRATCH_LOCK) {
                if (sScratch.length < count) sScratch = new int[count];
                in.asIntBuffer().get(sScratch, 0, count);
                bitmap.setPixels(sScratch, 0, width, 0, 0, width, height);
            }
        } else {
            int[] pixels = new int[count];
            in.asIntBuffer().get(pixels, 0, count);
            bitmap.setPixels(pixels, 0, width, 0, 0, width, height);
        }
        return bitmap;
    }

    /** 句柄型 raw ARGB 直接由 native 解码，不经过 Java byte[]/int[]。 */
    public static Bitmap decodeDirect(SceneResource resource) {
        if (resource == null || resource.kind != 2 || resource.handle == 0) {
            return null;
        }
        try {
            return com.nestvm.host.NativeBridge
                    .nativeDecodeSceneResourceBitmap(resource.handle);
        } catch (Throwable ignored) {
            return null;
        }
    }

    public static Bitmap decode(SceneResource resource) {
        if (resource == null) return null;
        if (resource.kind == 2 && resource.handle != 0) {
            Bitmap direct = decodeDirect(resource);
            if (direct != null) return direct;
        }
        if (!resource.hasBytes()) return null;
        final byte[] bytes = resource.bytes;
        final int offset = resource.bytesOffset;
        final int length = resource.bytesLength;
        if (resource.kind == 3) {
            return BitmapFactory.decodeByteArray(bytes, offset, length);
        }
        if (resource.kind != 2 || length < 8) return null;
        ByteBuffer in = ByteBuffer.wrap(bytes, offset, length).slice()
                .order(ByteOrder.LITTLE_ENDIAN);
        int width = in.getInt();
        int height = in.getInt();
        if (width <= 0 || height <= 0
                || (long) width * height > 16_777_216L) {
            return null;
        }
        long count = (long) width * height;
        if (in.remaining() < count * 4L) return null;
        if (count > 500_000L) {
            StackTraceElement[] st = new Throwable().getStackTrace();
            StringBuilder sb = new StringBuilder();
            for (int i = 0; i < Math.min(6, st.length); i++) {
                sb.append(st[i].getClassName()).append('.')
                        .append(st[i].getMethodName()).append(':')
                        .append(st[i].getLineNumber()).append(' ');
            }
            android.util.Log.w("NestVmBigBmp", "codec raw r=" + resource.resourceId
                    + " g=" + resource.generation + " " + width + "x" + height
                    + " h=" + resource.handle + " " + sb);
        }
        return decodeArgbInts(in, width, height, (int) count);
    }

    private SceneBitmapCodec() {
    }
}