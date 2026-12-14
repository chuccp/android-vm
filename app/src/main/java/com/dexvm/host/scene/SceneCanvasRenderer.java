package com.dexvm.host.scene;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;
import android.text.Layout;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.text.style.BackgroundColorSpan;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.text.style.StrikethroughSpan;
import android.text.style.StyleSpan;
import android.text.style.TypefaceSpan;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Set;

/** Draws one Scene node and owns the bounded resources needed to do so. */
final class SceneCanvasRenderer {
    private static final int MAX_BITMAP_CACHE = 96;
    private static final long MAX_BITMAP_CACHE_BYTES = 32L * 1024L * 1024L;
    private static final int MAX_DRAWABLE_CACHE = 128;
    private static final int MAX_DRAW_STREAM_CACHE = 96;
    private static final int MAX_TEXT_LAYOUT_CACHE = 256;

    private final GuestSceneView scene;
    private final Paint paint =
            new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final LinkedHashMap<Long, Bitmap> bitmapCache =
            new LinkedHashMap<>(64, 0.75f, true);
    private final LinkedHashMap<Long, Drawable> drawableCache =
            new LinkedHashMap<>(64, 0.75f, true);
    private final LinkedHashMap<Long, Drawable> drawStreamCache =
            new LinkedHashMap<>(64, 0.75f, true);
    private final LinkedHashMap<Integer, Bitmap> guestBitmapCache =
            new LinkedHashMap<>(32, 0.75f, true);
    private final LinkedHashMap<Long, TextLayoutCacheEntry> textLayoutCache =
            new LinkedHashMap<>(64, 0.75f, true);
    private ApkDrawableLoader drawableLoader;

    SceneCanvasRenderer(GuestSceneView scene) {
        this.scene = scene;
    }

    void setApkPath(String apkPath) {
        if (drawableLoader != null) drawableLoader.close();
        drawableLoader = apkPath == null
                ? null : new ApkDrawableLoader(scene.getContext(), apkPath);
        drawableCache.clear();
        drawStreamCache.clear();
        guestBitmapCache.clear();
        textLayoutCache.clear();
    }

    void draw(Canvas canvas, SceneDecoder.Node node) {
        float effectiveAlpha = scene.effectiveAlpha(node);
        if (effectiveAlpha <= 0f) return;
        final int width = Math.max(0, node.bounds[2] - node.bounds[0]);
        final int height = Math.max(0, node.bounds[3] - node.bounds[1]);
        if (width == 0 || height == 0) return;
        int save = canvas.save();
        float[] origin = scene.absoluteOrigin(node);
        canvas.translate(origin[0], origin[1]);
        float scaleX = (float) Math.hypot(node.matrix[0], node.matrix[1]);
        float scaleY = (float) Math.hypot(node.matrix[3], node.matrix[4]);
        // 旋转角取 atan2(skewY, scaleX)：场景矩阵按 Android Matrix 的
        // [scaleX, skewX, transX, skewY, scaleY, transY] 排列，旋转 θ 时
        // skewX = -sin、skewY = sin。此前用 atan2(skewX, scaleX) 得到的是 -θ，
        // 旋转节点（ExpandableListView 的组指示器）会被镜像成反方向。
        float rotation =
                (float) Math.toDegrees(Math.atan2(node.matrix[3], node.matrix[0]));
        if (rotation != 0f) canvas.rotate(rotation);
        if (scaleX != 1f || scaleY != 1f) canvas.scale(scaleX, scaleY);
        if ((node.flags & SceneDecoder.FLAG_CLIP_TO_BOUNDS) != 0) {
            canvas.clipRect(0, 0, width, height);
        }
        int alpha = Math.max(0, Math.min(255, Math.round(effectiveAlpha * 255f)));
        int layer = alpha < 255
                ? canvas.saveLayerAlpha(0, 0, width, height, alpha)
                : canvas.save();
        if (isDrawerSurface(node, width, height)) {
            paint.setColor(Color.WHITE);
            paint.setStyle(Paint.Style.FILL);
            canvas.drawRect(0, 0, width, height, paint);
        }
        drawBackground(canvas, node, width, height);
        drawContent(canvas, node, width, height);
        drawOverscrollGlow(canvas, width, height,
                node.overscroll[0], node.overscroll[1], 1f);
        canvas.restoreToCount(layer);
        canvas.restoreToCount(save);
    }

    private boolean isDrawerSurface(SceneDecoder.Node node, int width, int height) {
        return node.parentId != 0xFFFFFFFF
                && node.bounds[0] == 0
                && width >= 120
                && width < scene.getWidth()
                && height >= scene.getHeight() * 9 / 10;
    }

    void drawNodeBackground(Canvas canvas, SceneDecoder.Node node) {
        int width = Math.max(0, node.bounds[2] - node.bounds[0]);
        int height = Math.max(0, node.bounds[3] - node.bounds[1]);
        if (width == 0 || height == 0) return;
        int save = canvas.save();
        float[] origin = scene.absoluteOrigin(node);
        canvas.translate(origin[0], origin[1]);
        float scaleX = (float) Math.hypot(node.matrix[0], node.matrix[1]);
        float scaleY = (float) Math.hypot(node.matrix[3], node.matrix[4]);
        float rotation =
                (float) Math.toDegrees(Math.atan2(node.matrix[3], node.matrix[0]));
        if (rotation != 0f) canvas.rotate(rotation);
        if (scaleX != 1f || scaleY != 1f) canvas.scale(scaleX, scaleY);
        drawBackground(canvas, node, width, height);
        canvas.restoreToCount(save);
    }

    void drawOverscrollGlow(Canvas canvas, int width, int height,
                            int overscrollX, int overscrollY,
                            float alphaMultiplier) {
        if (overscrollX == 0 && overscrollY == 0) return;
        Paint glow = new Paint(Paint.ANTI_ALIAS_FLAG);
        int strength = Math.min(180, Math.round(180f
                * Math.max(Math.abs(overscrollX), Math.abs(overscrollY)) / 48f));
        strength = Math.max(32, strength);
        strength = Math.max(0, Math.min(255, Math.round(
                strength * Math.max(0f, Math.min(1f, alphaMultiplier)))));
        int edge = Color.argb(strength, 0, 0, 0);
        int clear = Color.TRANSPARENT;
        if (overscrollY < 0) {
            int thickness = Math.min(height, Math.max(1, Math.abs(overscrollY)));
            glow.setShader(new LinearGradient(0, 0, 0, thickness,
                    edge, clear, Shader.TileMode.CLAMP));
            canvas.drawRect(0, 0, width, thickness, glow);
        } else if (overscrollY > 0) {
            int thickness = Math.min(height, Math.max(1, overscrollY));
            glow.setShader(new LinearGradient(0, height, 0, height - thickness,
                    edge, clear, Shader.TileMode.CLAMP));
            canvas.drawRect(0, height - thickness, width, height, glow);
        }
        if (overscrollX < 0) {
            int thickness = Math.min(width, Math.max(1, Math.abs(overscrollX)));
            glow.setShader(new LinearGradient(0, 0, thickness, 0,
                    edge, clear, Shader.TileMode.CLAMP));
            canvas.drawRect(0, 0, thickness, height, glow);
        } else if (overscrollX > 0) {
            int thickness = Math.min(width, Math.max(1, overscrollX));
            glow.setShader(new LinearGradient(width, 0, width - thickness, 0,
                    edge, clear, Shader.TileMode.CLAMP));
            canvas.drawRect(width - thickness, 0, width, height, glow);
        }
    }

    void syncResources(Map<Integer, SceneDecoder.Resource> previous,
                       Map<Integer, SceneDecoder.Resource> current) {
        Set<Long> liveKeys = new java.util.HashSet<>();
        boolean changed = previous.size() != current.size();
        for (SceneDecoder.Resource resource : current.values()) {
            liveKeys.add(resourceCacheKey(resource.resourceId, resource.generation));
        }
        for (SceneDecoder.Resource old : previous.values()) {
            SceneDecoder.Resource next = current.get(old.resourceId);
            if (next != null && old.generation == next.generation
                    && Arrays.equals(old.bytes, next.bytes)) {
                continue;
            }
            changed = true;
            removeResource(resourceCacheKey(old.resourceId, old.generation));
            if (next != null) {
                removeResource(resourceCacheKey(next.resourceId, next.generation));
            }
        }
        bitmapCache.keySet().removeIf(key -> !liveKeys.contains(key));
        drawableCache.keySet().removeIf(key -> !liveKeys.contains(key));
        drawStreamCache.keySet().removeIf(key -> !liveKeys.contains(key));
        if (changed) textLayoutCache.clear();
    }

    void close() {
        clearCache();
        if (drawableLoader != null) {
            drawableLoader.close();
            drawableLoader = null;
        }
    }

    void clearCache() {
        bitmapCache.clear();
        drawableCache.clear();
        drawStreamCache.clear();
        guestBitmapCache.clear();
        textLayoutCache.clear();
    }

    private void removeResource(long key) {
        bitmapCache.remove(key);
        drawableCache.remove(key);
        drawStreamCache.remove(key);
    }

    private void drawBackground(Canvas canvas, SceneDecoder.Node node,
                                int width, int height) {
        Drawable background = null;
        if (node.backgroundResourceId != 0) {
            long cacheKey =
                    resourceCacheKey(node.backgroundResourceId, node.generation);
            background = drawableCache.get(cacheKey);
            if (background == null) {
                SceneDecoder.Resource encoded = scene.resource(node.backgroundResourceId);
                background = encoded == null ? null
                        : SceneDrawableDecoder.decode(encoded.bytes);
                if (background != null) {
                    drawableCache.put(cacheKey, background);
                    trimMap(drawableCache, MAX_DRAWABLE_CACHE);
                }
            }
        }
        if (background == null && node.guestBackgroundResource != 0
                && drawableLoader != null) {
            background = drawableLoader.load(node.guestBackgroundResource);
        }
        if (background != null) {
            if (node.backgroundTint != 0) background.setTint(node.backgroundTint);
            background.setBounds(0, 0, width, height);
            background.draw(canvas);
        } else if (Color.alpha(node.backgroundColor) != 0) {
            paint.setColor(node.backgroundColor);
            paint.setStyle(Paint.Style.FILL);
            canvas.drawRect(0, 0, width, height, paint);
        }
    }

    private void drawContent(Canvas canvas, SceneDecoder.Node node,
                             int width, int height) {
        if (node.kind == SceneDecoder.NODE_SURFACE
                || node.kind == SceneDecoder.NODE_PLUGIN) {
            if (node.imageResourceId != 0) {
                Bitmap bitmap = imageBitmap(node);
                if (bitmap != null) drawBitmap(canvas, bitmap, node, width, height);
            }
            return;
        }
        // 宿主 TextView 已自行绘制背景与文本：再回放 guest 录制的绘制命令流，
        // 同一文本会被画两次且字距口径不同而横向错位（"GUEST 线程" 显示成
        // "GUIEST"）。宿主可绘文本时整段命令流跳过。
        if (scene.hostViewDrawsText(node.objectId)) return;
        SceneDecoder.Resource draw = scene.resource(node.drawResourceId);
        if (draw != null) {
            long cacheKey = resourceCacheKey(node.drawResourceId, node.generation);
            Drawable drawable = drawStreamCache.get(cacheKey);
            if (drawable == null) {
                drawable = SceneDrawCommandDrawable.decode(draw.bytes);
                if (drawable != null) {
                    drawStreamCache.put(cacheKey, drawable);
                    trimMap(drawStreamCache, MAX_DRAW_STREAM_CACHE);
                }
            }
            if (drawable != null) {
                drawable.setBounds(0, 0, width, height);
                drawable.draw(canvas);
            }
        }
        if (!node.text.isEmpty() && (node.kind == SceneDecoder.NODE_TEXT
                || node.kind == SceneDecoder.NODE_EDITABLE
                || node.kind == SceneDecoder.NODE_GROUP
                || node.kind == SceneDecoder.NODE_DRAW)) {
            if (scene.isEditorBound(node.objectId)) return;
            // Toolbar：标题 + 副标题两行，左对齐在 72dp 处（直装用
            // Toolbar 默认内容内距 16dp + 导航图标 56dp）。
            if (node.className != null && node.className.contains("Toolbar")
                    && !node.subtitle.isEmpty()) {
                drawToolbarTwoLines(canvas, node, width, height);
                return;
            }
            // 已由宿主 TextView 自己绘制同一段文本：再画一次会与宿主字距不一致
            // 而横向错位叠字（实证："GUEST 线程" 显示成 "GUIEST"）。
            if (scene.hostViewDrawsText(node.objectId)) return;
            paint.setStyle(Paint.Style.FILL);
            drawSceneText(canvas, node, width, height);
        }
        if (node.kind == SceneDecoder.NODE_IMAGE || node.imageResourceId != 0) {
            Bitmap bitmap = imageBitmap(node);
            if (bitmap != null) drawBitmap(canvas, bitmap, node, width, height);
        }
    }

    private void drawSceneText(Canvas canvas, SceneDecoder.Node node,
                               int width, int height) {
        final int textWidth = Math.max(1, width);
        final int signature = textLayoutSignature(node, textWidth, height);
        final long cacheKey = resourceCacheKey(node.objectId, node.generation);
        TextLayoutCacheEntry cached = textLayoutCache.get(cacheKey);
        StaticLayout layout;
        if (cached != null && cached.signature == signature) {
            layout = cached.layout;
        } else {
            TextPaint textPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
            // 无 textSize 的节点（Toolbar/ViewFlipper 这类容器承载标题）此前按
            // height*0.7 兜底：168px 高的 Toolbar 会得到 117px 标题，与直装的
            // ~20sp（约 55px）差一倍。改用约 0.33 比例并加 64px 上限。
            textPaint.setTextSize(node.textSize > 0f
                    ? node.textSize
                    : Math.max(12f, Math.min(height * 0.33f, 64f)));
            textPaint.setColor(node.textColor != 0 ? node.textColor : 0xFF000000);
            textPaint.setLetterSpacing(node.letterSpacing);
            if (node.textStyle != 0) {
                textPaint.setTypeface(android.graphics.Typeface.create(
                        android.graphics.Typeface.DEFAULT, node.textStyle));
            }
            CharSequence text = spannedText(node);
            StaticLayout.Builder builder = StaticLayout.Builder.obtain(
                    text, 0, text.length(), textPaint, textWidth);
            builder.setAlignment(textAlignment(node))
                    .setIncludePad(node.includeFontPadding)
                    .setLineSpacing(node.lineSpacingExtra,
                            node.lineSpacingMultiplier <= 0f
                                    ? 1f : node.lineSpacingMultiplier);
            if (node.textMaxLines > 0) builder.setMaxLines(node.textMaxLines);
            if (node.textEllipsize >= 0) {
                TextUtils.TruncateAt[] values = TextUtils.TruncateAt.values();
                builder.setEllipsize(values[Math.max(0,
                        Math.min(node.textEllipsize, values.length - 1))]);
            }
            layout = builder.build();
            textLayoutCache.put(cacheKey,
                    new TextLayoutCacheEntry(signature, layout));
            trimMap(textLayoutCache, MAX_TEXT_LAYOUT_CACHE);
        }
        int vertical = (node.textGravity >> 4) & 0x7;
        float top = vertical == 1 ? (height - layout.getHeight()) * 0.5f
                : vertical == 5 ? height - layout.getHeight() : 0f;
        int save = canvas.save();
        canvas.clipRect(0, 0, width, height);
        canvas.translate(0, top);
        layout.draw(canvas);
        canvas.restoreToCount(save);
    }

    /**
     * Toolbar 两行：标题 + 副标题。
     *
     * <p>直装用平台 Toolbar 的默认内容内距：导航图标 56dp 之后从 72dp 起排，
     * 标题在上、副标题（当前 section 名）在下一行、灰色。桥接版此前只有一个
     * 居中的标题，副标题整行缺失。
     */
    private void drawToolbarTwoLines(Canvas canvas, SceneDecoder.Node node,
                                     int width, int height) {
        final float density = scene.getResources() == null ? 3.0f
                : scene.getResources().getDisplayMetrics().density;
        final float inset = 72f * density;
        // 字号与行位按直装实测固定：标题 20sp、副标题 13sp；标题墨迹中心在栏高
        // 35.4%、副标题在 77.7%（栏高 168px 时分别是 59.5 与 130.5）。
        // 此前标题取 node.textSize、副标题按 0.65 倍推算并整体居中，两行被压到
        // 相距 1px（直装是 20px），标题还整体低了 16px。
        final float titleSize = 20f * density;
        // 副标题 16sp：直装墨迹 406x46（"Dialogs & feedback"），13sp 只有 330x37。
        final float subtitleSize = 16f * density;
        TextPaint titlePaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
        titlePaint.setTextSize(titleSize);
        titlePaint.setColor(node.textColor != 0 ? node.textColor : 0xFF0E3731);
        TextPaint subtitlePaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
        subtitlePaint.setTextSize(subtitleSize);
        subtitlePaint.setColor(0xFF666666);
        final boolean hasSubtitle = !node.subtitle.isEmpty();
        // 按墨迹中心定位（直装实测比例），不再"整体居中 + 固定间距"。
        final Paint.FontMetrics tm = titlePaint.getFontMetrics();
        final Paint.FontMetrics sm = subtitlePaint.getFontMetrics();
        final float titleBaseline = height * 0.330f - (tm.ascent + tm.descent) * 0.5f;
        final float subtitleBaseline = height * 0.762f - (sm.ascent + sm.descent) * 0.5f;
        int save = canvas.save();
        canvas.clipRect(0, 0, width, height);
        canvas.drawText(node.text, inset, titleBaseline, titlePaint);
        if (hasSubtitle) {
            canvas.drawText(node.subtitle, inset, subtitleBaseline, subtitlePaint);
        }
        canvas.restoreToCount(save);
    }

    private static Layout.Alignment textAlignment(SceneDecoder.Node node) {
        // Toolbar 标题在直装里是水平居中（Material Theme 的 titleTextAppearance），
        // 而 guest 导出的 textGravity 带着 END 位，照搬会渲染成右对齐。
        if (node.className != null && node.className.contains("Toolbar")) {
            return Layout.Alignment.ALIGN_CENTER;
        }
        int horizontal = node.textGravity & 0x7;
        return horizontal == 1
                ? Layout.Alignment.ALIGN_CENTER
                : (horizontal & 0x5) == 0x5
                        ? Layout.Alignment.ALIGN_OPPOSITE
                        : Layout.Alignment.ALIGN_NORMAL;
    }

    private static int textLayoutSignature(
            SceneDecoder.Node node, int width, int height) {
        int result = width;
        result = 31 * result + height;
        result = 31 * result + node.text.hashCode();
        result = 31 * result + node.textSpanResourceId;
        result = 31 * result + node.textGravity;
        result = 31 * result + node.textMaxLines;
        result = 31 * result + node.textEllipsize;
        result = 31 * result + node.textStyle;
        result = 31 * result + (node.includeFontPadding ? 1 : 0);
        result = 31 * result + Float.floatToIntBits(node.textSize);
        result = 31 * result + node.textColor;
        result = 31 * result + Float.floatToIntBits(node.letterSpacing);
        result = 31 * result + Float.floatToIntBits(node.lineSpacingExtra);
        result = 31 * result + Float.floatToIntBits(node.lineSpacingMultiplier);
        return result;
    }

    private CharSequence spannedText(SceneDecoder.Node node) {
        if (node.textSpanResourceId == 0) return node.text;
        SceneDecoder.Resource resource = scene.resource(node.textSpanResourceId);
        if (resource == null || resource.bytes == null || resource.bytes.length < 4) {
            return node.text;
        }
        SpannableString styled = new SpannableString(node.text);
        ByteBuffer in =
                ByteBuffer.wrap(resource.bytes).order(ByteOrder.LITTLE_ENDIAN);
        in.getInt();
        while (in.remaining() >= 16) {
            int type = in.getInt();
            int start = Math.max(0, Math.min(in.getInt(), styled.length()));
            int end = Math.max(start, Math.min(in.getInt(), styled.length()));
            int value = in.getInt();
            Object span = type == 1 ? new ForegroundColorSpan(value)
                    : type == 2 ? new BackgroundColorSpan(value)
                    : type == 3 ? new StyleSpan(value)
                    : type == 4 ? new RelativeSizeSpan(value / 1000f)
                    : type == 5 ? new StrikethroughSpan()
                    : type == 6 && value != 0 ? new TypefaceSpan("monospace")
                    : null;
            if (span != null && end > start) {
                styled.setSpan(span, start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            }
        }
        return styled;
    }

    private Bitmap imageBitmap(SceneDecoder.Node node) {
        long cacheKey = resourceCacheKey(node.imageResourceId, node.generation);
        Bitmap bitmap = bitmapCache.get(cacheKey);
        if (bitmap != null) return bitmap;
        if (node.imageResourceId != 0) {
            bitmap = decodeBitmap(scene.resource(node.imageResourceId));
            if (bitmap != null) {
                bitmapCache.put(cacheKey, bitmap);
                trimBitmapCache();
                return bitmap;
            }
        }
        if (node.guestImageResource != 0 && drawableLoader != null) {
            bitmap = guestBitmapCache.get(node.guestImageResource);
            if (bitmap != null) return bitmap;
            Drawable drawable = drawableLoader.load(node.guestImageResource);
            if (drawable != null) {
                int width = Math.max(1, drawable.getIntrinsicWidth());
                int height = Math.max(1, drawable.getIntrinsicHeight());
                bitmap = Bitmap.createBitmap(
                        width, height, Bitmap.Config.ARGB_8888);
                Canvas target = new Canvas(bitmap);
                drawable.setBounds(0, 0, width, height);
                drawable.draw(target);
                guestBitmapCache.put(node.guestImageResource, bitmap);
                trimMap(guestBitmapCache, MAX_BITMAP_CACHE);
            }
        }
        return bitmap;
    }

    private void drawBitmap(Canvas canvas, Bitmap bitmap, SceneDecoder.Node node,
                            int width, int height) {
        float sx = width / (float) Math.max(1, bitmap.getWidth());
        float sy = height / (float) Math.max(1, bitmap.getHeight());
        if (node.imageScaleType == 5 || node.imageScaleType == 6
                || node.imageScaleType == 7) {
            float scale = node.imageScaleType == 7
                    ? Math.min(sx, sy) : Math.max(sx, sy);
            float drawW = bitmap.getWidth() * scale;
            float drawH = bitmap.getHeight() * scale;
            RectF target = new RectF(
                    (width - drawW) * 0.5f, (height - drawH) * 0.5f,
                    (width + drawW) * 0.5f, (height + drawH) * 0.5f);
            canvas.save();
            canvas.clipRect(0, 0, width, height);
            canvas.drawBitmap(bitmap, null, target, paint);
            canvas.restore();
            return;
        }
        canvas.drawBitmap(bitmap, null, new RectF(0, 0, width, height), paint);
    }

    private static long resourceCacheKey(int resourceId, int generation) {
        return ((long) generation << 32) | (resourceId & 0xFFFFFFFFL);
    }

    private static <K, V> void trimMap(
            LinkedHashMap<K, V> cache, int maxEntries) {
        Iterator<Map.Entry<K, V>> iterator = cache.entrySet().iterator();
        while (cache.size() > maxEntries && iterator.hasNext()) {
            iterator.next();
            iterator.remove();
        }
    }

    private void trimBitmapCache() {
        trimMap(bitmapCache, MAX_BITMAP_CACHE);
        long bytes = 0;
        for (Bitmap bitmap : bitmapCache.values()) {
            if (bitmap != null && !bitmap.isRecycled()) bytes += bitmap.getByteCount();
        }
        Iterator<Map.Entry<Long, Bitmap>> iterator = bitmapCache.entrySet().iterator();
        while (bytes > MAX_BITMAP_CACHE_BYTES && iterator.hasNext()) {
            Bitmap bitmap = iterator.next().getValue();
            if (bitmap != null && !bitmap.isRecycled()) bytes -= bitmap.getByteCount();
            iterator.remove();
        }
    }

    private static Bitmap decodeBitmap(SceneDecoder.Resource resource) {
        if (resource == null || resource.bytes == null) return null;
        if (resource.kind == 3) {
            return BitmapFactory.decodeByteArray(
                    resource.bytes, 0, resource.bytes.length);
        }
        if (resource.kind != 2 || resource.bytes.length < 8) return null;
        ByteBuffer in =
                ByteBuffer.wrap(resource.bytes).order(ByteOrder.LITTLE_ENDIAN);
        int width = in.getInt();
        int height = in.getInt();
        if (width <= 0 || height <= 0
                || (long) width * height > 16_777_216L) {
            return null;
        }
        int count = width * height;
        if (in.remaining() < count * 4L) return null;
        int[] pixels = new int[count];
        for (int i = 0; i < count; i++) pixels[i] = in.getInt();
        Bitmap bitmap = Bitmap.createBitmap(
                width, height, Bitmap.Config.ARGB_8888);
        bitmap.setPixels(pixels, 0, width, 0, 0, width, height);
        return bitmap;
    }

    private static final class TextLayoutCacheEntry {
        final int signature;
        final StaticLayout layout;

        TextLayoutCacheEntry(int signature, StaticLayout layout) {
            this.signature = signature;
            this.layout = layout;
        }
    }
}
