package com.nestvm.host.scene.paint;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Decodes Guest Drawable specs without materializing a host widget. */
public final class SceneDrawableDecoder {
    public static Drawable decode(byte[] encoded) {
        return decode(encoded, 0, encoded == null ? 0 : encoded.length);
    }

    public static Drawable decode(byte[] encoded, int offset, int length) {
        if (encoded == null || length <= 0) return null;
        try {
            return decode(ByteBuffer.wrap(encoded, offset, length).slice()
                    .order(ByteOrder.LITTLE_ENDIAN));
        } catch (Throwable ignored) {
            return null;
        }
    }

    // 整屏像素规格句柄（kind=6）：原生侧首次下发整份 [kind=5] 字节，之后只下发
    // [kind=6][id]；宿主按 id 取一次并缓存，避免每帧新建数 MB 的 Java 大数组
    // （ART 大对象空闲链表与整屏 memcmp 的主要来源）。
    private static final int SPEC_STORE_MAX_BYTES = 32 << 20;
    private static final java.util.LinkedHashMap<Long, byte[]> SPEC_STORE =
            new java.util.LinkedHashMap<Long, byte[]>(16, 0.75f, true);
    private static long specStoreBytes = 0;
    private static volatile Runnable specMissListener;

    /** 句柄未命中（原生侧已淘汰）时回调：宿主据此请求一次全量帧。 */
    public static void setSpecMissListener(Runnable listener) {
        specMissListener = listener;
    }

    private static byte[] specBytes(long id) {
        synchronized (SPEC_STORE) {
            byte[] cached = SPEC_STORE.get(id);
            if (cached != null) return cached;
        }
        byte[] fetched;
        try {
            fetched = com.nestvm.host.NativeBridge.nativeGetDrawableSpec(id);
        } catch (Throwable ignored) {
            fetched = null;
        }
        if (fetched == null || fetched.length == 0) {
            Runnable listener = specMissListener;
            if (listener != null) listener.run();
            return null;
        }
        // 大规格（整屏像素 kind5）解码成 Drawable 后由渲染器 drawableCache 缓存，
        // 不再在 Java 侧复制一份数 MB byte[] 常驻 ART 堆；只缓存小规格。
        if (fetched.length <= (1 << 20)) {
            synchronized (SPEC_STORE) {
                SPEC_STORE.put(id, fetched);
                specStoreBytes += fetched.length;
                java.util.Iterator<java.util.Map.Entry<Long, byte[]>> it =
                        SPEC_STORE.entrySet().iterator();
                while (specStoreBytes > SPEC_STORE_MAX_BYTES && it.hasNext()) {
                    java.util.Map.Entry<Long, byte[]> eldest = it.next();
                    specStoreBytes -= eldest.getValue().length;
                    it.remove();
                }
            }
        }
        return fetched;
    }

    private static Drawable decode(ByteBuffer in) {
        int kind = in.get() & 0xFF;
        if (kind == 6) {
            if (in.remaining() < 8) return null;
            long id = in.getLong();
            Bitmap direct = null;
            try {
                direct = com.nestvm.host.NativeBridge.nativeDecodeDrawableSpecBitmap(id);
            } catch (Throwable ignored) {
                direct = null;
            }
            if (direct != null) {
                BitmapDrawable drawable = new BitmapDrawable(
                        android.content.res.Resources.getSystem(), direct);
                drawable.setGravity(android.view.Gravity.FILL);
                drawable.setFilterBitmap(true);
                return drawable;
            }
            byte[] spec = specBytes(id);
            if (spec == null) return null;
            return decode(ByteBuffer.wrap(spec).order(ByteOrder.LITTLE_ENDIAN));
        }
        if (kind == 1) return new ColorDrawable(in.getInt());
        if (kind == 2) {
            int shape = in.getInt();
            int orientation = in.getInt();
            int color = in.getInt();
            int colorCount = Math.max(0, Math.min(64, in.getInt()));
            int[] colors = new int[colorCount];
            for (int i = 0; i < colorCount; i++) colors[i] = in.getInt();
            float cornerRadius = in.getFloat();
            int radiusCount = Math.max(0, Math.min(8, in.getInt()));
            float[] radii = new float[radiusCount];
            for (int i = 0; i < radiusCount; i++) radii[i] = in.getFloat();
            int strokeWidth = in.getInt();
            int strokeColor = in.getInt();
            in.getFloat();
            in.getFloat();
            GradientDrawable.Orientation[] orientations =
                    GradientDrawable.Orientation.values();
            GradientDrawable drawable = new GradientDrawable(
                    orientations[Math.max(0, Math.min(orientation,
                            orientations.length - 1))],
                    colorCount > 0 ? colors : null);
            drawable.setShape(shape);
            if (colorCount == 0) drawable.setColor(color);
            drawable.setCornerRadius(cornerRadius);
            if (radiusCount == 8) drawable.setCornerRadii(radii);
            if (strokeWidth > 0) drawable.setStroke(strokeWidth, strokeColor);
            return drawable;
        }
        if (kind == 7) {
            if (in.remaining() < 4) return null;
            int gravity = in.getInt();
            Drawable inner = decode(in);
            if (inner instanceof BitmapDrawable) {
                BitmapDrawable bitmapDrawable = (BitmapDrawable) inner;
                bitmapDrawable.setGravity(gravity);
                bitmapDrawable.setFilterBitmap(true);
            }
            return inner;
        }
        if (kind == 5) {
            if (in.remaining() < 8) return null;
            int width = in.getInt();
            int height = in.getInt();
            long countL = (long) width * height;
            if (width <= 0 || height <= 0 || countL > 16_777_216L
                    || in.remaining() < countL * 4L) {
                return null;
            }
            int count = (int) countL;
            int[] pixels = new int[count];
            in.asIntBuffer().get(pixels);
            Bitmap bitmap = Bitmap.createBitmap(width, height,
                    Bitmap.Config.ARGB_8888);
            bitmap.setPixels(pixels, 0, width, 0, 0, width, height);
            BitmapDrawable drawable = new BitmapDrawable(
                    android.content.res.Resources.getSystem(), bitmap);
            drawable.setGravity(android.view.Gravity.FILL);
            drawable.setFilterBitmap(true);
            return drawable;
        }
        if (kind == 4) {
            int count = Math.max(0, Math.min(8, in.getInt()));
            Drawable[] layers = new Drawable[count];
            for (int i = 0; i < count; i++) layers[i] = decode(in);
            return new LayerDrawable(layers);
        }
        if (kind == 3) {
            int state = in.get() & 0xFF;
            Drawable base = decode(in);
            Drawable focused = decode(in);
            Drawable picked = decode(in);
            Drawable pickedFocused = decode(in);
            return new FocusSkin(base, focused, picked, pickedFocused, state);
        }
        return null;
    }

    private static final class FocusSkin extends Drawable {
        private final Drawable base;
        private final Drawable focused;
        private final Drawable picked;
        private final Drawable pickedFocused;
        private boolean isFocused;
        private boolean isPicked;

        FocusSkin(Drawable base, Drawable focused, Drawable picked,
                  Drawable pickedFocused, int state) {
            this.base = base;
            this.focused = focused;
            this.picked = picked;
            this.pickedFocused = pickedFocused;
            isFocused = (state & 1) != 0;
            isPicked = (state & 2) != 0;
        }

        private Drawable active() {
            if (isPicked && isFocused) return pickedFocused;
            if (isPicked) return picked;
            if (isFocused) return focused;
            return base;
        }

        @Override
        public void draw(Canvas canvas) {
            Drawable first = base;
            Drawable second = active();
            if (first != null) first.draw(canvas);
            if (second != null && second != first) second.draw(canvas);
        }

        @Override
        protected void onBoundsChange(Rect bounds) {
            setBounds(base, bounds);
            setBounds(focused, bounds);
            setBounds(picked, bounds);
            setBounds(pickedFocused, bounds);
        }

        @Override
        public void setAlpha(int alpha) {
            setAlpha(base, alpha);
            setAlpha(focused, alpha);
            setAlpha(picked, alpha);
            setAlpha(pickedFocused, alpha);
        }

        @Override
        public void setColorFilter(ColorFilter filter) {
            setFilter(base, filter);
            setFilter(focused, filter);
            setFilter(picked, filter);
            setFilter(pickedFocused, filter);
        }

        @Override
        public int getOpacity() {
            return PixelFormat.TRANSLUCENT;
        }

        private static void setBounds(Drawable drawable, Rect bounds) {
            if (drawable != null) drawable.setBounds(bounds);
        }

        private static void setAlpha(Drawable drawable, int alpha) {
            if (drawable != null) drawable.setAlpha(alpha);
        }

        private static void setFilter(Drawable drawable, ColorFilter filter) {
            if (drawable != null) drawable.setColorFilter(filter);
        }
    }

    private SceneDrawableDecoder() {
    }
}
