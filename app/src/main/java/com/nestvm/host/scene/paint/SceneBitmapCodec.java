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
    public static Bitmap decode(SceneResource resource) {
        if (resource == null || !resource.hasBytes()) return null;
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
        int[] pixels = new int[(int) count];
        in.asIntBuffer().get(pixels);
        Bitmap bitmap = Bitmap.createBitmap(
                width, height, Bitmap.Config.ARGB_8888);
        bitmap.setPixels(pixels, 0, width, 0, 0, width, height);
        return bitmap;
    }

    private SceneBitmapCodec() {
    }
}