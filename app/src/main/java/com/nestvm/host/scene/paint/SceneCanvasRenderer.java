package com.nestvm.host.scene.paint;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.text.Layout;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.text.style.AbsoluteSizeSpan;
import android.text.style.BackgroundColorSpan;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.text.style.StrikethroughSpan;
import android.text.style.StyleSpan;
import android.text.style.TypefaceSpan;
import android.text.style.UnderlineSpan;

import com.nestvm.host.scene.ApkDrawableLoader;
import com.nestvm.host.scene.diagnostics.SceneDiagnostics;
import com.nestvm.host.scene.diagnostics.SceneDiagnostics;
import com.nestvm.host.scene.codec.SceneResourcePayloads;
import com.nestvm.host.scene.geometry.SceneGeometry;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneResource;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Set;

/** Draws one Scene node and owns the bounded resources needed to do so. */
public final class SceneCanvasRenderer {
    private static final int MAX_BITMAP_CACHE = 128;
    private static final long MAX_BITMAP_CACHE_BYTES = 3L * 1024L * 1024L;
    private static final long MAX_GUEST_BITMAP_CACHE_BYTES = 3L * 1024L * 1024L;
    // draw 命令流里的 OP_DRAW_BITMAP 会把像素内联解出 Bitmap（每条命令独立）。
    // 原来 drawStreamCache 只按 512 项封顶，不含字节预算且淘汰/资源移除时
    // 不 recycle Bitmap：知乎 feed 实测 52 张常驻 ~23.5MB，滚动后继续增长。
    private static final long MAX_DRAW_STREAM_BITMAP_BYTES = 8L * 1024L * 1024L;
    private static final int MAX_DRAWABLE_CACHE = 512;
    private static final int MAX_DRAW_STREAM_CACHE = 512;
    private static final int MAX_TEXT_LAYOUT_CACHE = 256;

    private final android.content.Context context;
    private final SceneStore store;
    private final SceneGeometry geometry;
    private final SceneDiagnostics diagnostics;
    public static volatile boolean DEBUG_TRACE = false;
    private long lastTraceCheckMs = 0;
    private final Paint paint =
            new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final LinkedHashMap<Long, Bitmap> bitmapCache =
            new LinkedHashMap<>(64, 0.75f, true);
    private final LinkedHashMap<Long, Drawable> drawableCache =
            new LinkedHashMap<>(64, 0.75f, true);
    private final LinkedHashMap<Long, Drawable> overlayDrawCache =
            new LinkedHashMap<>(16, 0.75f, true) {
                @Override
                protected boolean removeEldestEntry(Map.Entry<Long, Drawable> eldest) {
                    if (size() <= MAX_DRAW_STREAM_CACHE) return false;
                    releaseDrawable(eldest.getValue());
                    return true;
                }
            };
    private final LinkedHashMap<Long, Drawable> drawStreamCache =
            new LinkedHashMap<>(64, 0.75f, true);
    private final LinkedHashMap<Long, Drawable> foregroundDrawCache =
            new LinkedHashMap<>(16, 0.75f, true) {
                @Override
                protected boolean removeEldestEntry(Map.Entry<Long, Drawable> eldest) {
                    if (size() <= MAX_DRAW_STREAM_CACHE) return false;
                    releaseDrawable(eldest.getValue());
                    return true;
                }
            };
    private final LinkedHashMap<Long, Bitmap> guestBitmapCache =
            new LinkedHashMap<>(32, 0.75f, true);
    private final LinkedHashMap<Long, TextLayoutCacheEntry> textLayoutCache =
            new LinkedHashMap<>(64, 0.75f, true);
    private static final java.util.HashMap<String, android.graphics.Typeface>
            CUSTOM_TYPEFACES = new java.util.HashMap<>();
    private ApkDrawableLoader drawableLoader;
    private final float[] ancestorScratch = new float[6];
    private final float[] matrixScratch = new float[9];
    private final Matrix concatMatrix = new Matrix();

    /**
     * 应用节点绘制变换：祖先 rotation/scale（各绕自身中心）→ 节点绝对原点 →
     * 节点自身 rotation/scale（绕 view 中心，对齐 AOSP 默认 pivot）→ 越界拉伸。
     */
    private void applyNodeCanvasTransform(Canvas canvas, SceneNode node,
                                          int width, int height, float stretchX, float stretchY) {
        if (geometry.ancestorTransform(node, ancestorScratch)) {
            matrixScratch[0] = ancestorScratch[0];
            matrixScratch[1] = ancestorScratch[1];
            matrixScratch[2] = ancestorScratch[2];
            matrixScratch[3] = ancestorScratch[3];
            matrixScratch[4] = ancestorScratch[4];
            matrixScratch[5] = ancestorScratch[5];
            matrixScratch[6] = 0f;
            matrixScratch[7] = 0f;
            matrixScratch[8] = 1f;
            concatMatrix.setValues(matrixScratch);
            canvas.concat(concatMatrix);
        }
        canvas.translate(geometry.originX(node), geometry.originY(node));
        float scaleX = geometry.scaleX(node);
        float scaleY = geometry.scaleY(node);
        float rotation = geometry.rotationDegrees(node);
        if (rotation != 0f || scaleX != 1f || scaleY != 1f) {
            float cx = width * 0.5f;
            float cy = height * 0.5f;
            canvas.translate(cx, cy);
            if (rotation != 0f) canvas.rotate(rotation);
            if (scaleX != 1f || scaleY != 1f) canvas.scale(scaleX, scaleY);
            canvas.translate(-cx, -cy);
        }
        if (stretchX != 1f || stretchY != 1f) {
            canvas.scale(stretchX, stretchY);
        }
    }

    SceneCanvasRenderer(android.content.Context context, SceneStore store,
                        SceneGeometry geometry, SceneDiagnostics diagnostics) {
        this.context = context;
        this.store = store;
        this.geometry = geometry;
        this.diagnostics = diagnostics;
    }

    private void markError(SceneNode node, String message) {
        if (node == null || node.adapterError != null) return;
        node.adapterError = message;
        if (diagnostics != null) diagnostics.recordNodeError(node, message);
    }

    private boolean debugTrace() {
        long now = android.os.SystemClock.elapsedRealtime();
        if (now - lastTraceCheckMs >= 400) {
            lastTraceCheckMs = now;
            try {
                DEBUG_TRACE = new java.io.File(context.getFilesDir(), "btrace").exists();
            } catch (Throwable ignored) {
                DEBUG_TRACE = false;
            }
        }
        return DEBUG_TRACE;
    }

    static boolean traceable(SceneNode node) {
        if (node == null) return false;
        int w = node.bounds[2] - node.bounds[0];
        int h = node.bounds[3] - node.bounds[1];
        if (w <= 0 || h <= 0) return false;
        return node.guestBackgroundResource != 0 || node.backgroundResourceId != 0
                || node.drawResourceId != 0 || node.imageResourceId != 0
                || node.guestImageResource != 0 || node.kind == SceneSemantics.NODE_IMAGE;
    }

    private void traceNode(String phase, SceneNode node, Object detail) {
        android.util.Log.i("NestVmBgTrace", phase + " id=" + node.objectId
                + " k=" + node.kind + " r=" + node.semanticRole + " p=" + node.renderPath
                + " b=" + node.bounds[0] + "," + node.bounds[1] + ","
                + node.bounds[2] + "," + node.bounds[3]
                + " o=" + geometry.originX(node) + "," + geometry.originY(node)
                + " gr=" + node.guestBackgroundResource + " br=" + node.backgroundResourceId
                + " dr=" + node.drawResourceId + " ir=" + node.imageResourceId
                + " gir=" + node.guestImageResource + " a=" + node.alpha
                + " fl=" + node.flags + " d=" + detail);
    }

    void setApkPath(String apkPath) {
        if (drawableLoader != null) drawableLoader.close();
        drawableLoader = apkPath == null
                ? null : new com.nestvm.host.scene.ApkDrawableLoader(context, apkPath);
        drawableCache.clear();
        drawStreamCache.clear();
        overlayDrawCache.clear();
        foregroundDrawCache.clear();
        guestBitmapCache.clear();
        textLayoutCache.clear();
    }

    /** Conservative viewport cull test (shadows/strokes get a small margin). */
    boolean intersectsClip(SceneNode node, RectF clip) {
        if (node == null || clip == null || clip.isEmpty()) return false;
        int width = Math.max(0, node.bounds[2] - node.bounds[0]);
        int height = Math.max(0, node.bounds[3] - node.bounds[1]);
        if (width == 0 || height == 0) return false;
        // 必须用含祖先 scale/rotation 的屏幕包围盒做剔除，否则缩放容器内
        // 靠近屏幕边缘的可见子项会因未变换原点越界而被错误跳过。
        int[] tb = new int[4];
        geometry.transformedBounds(node, width, height, tb);
        final float margin = 24f;
        return tb[2] + margin >= clip.left && tb[0] - margin <= clip.right
                && tb[3] + margin >= clip.top && tb[1] - margin <= clip.bottom;
    }

    void draw(Canvas canvas, SceneNode node) {
        boolean trace = debugTrace();
        float effectiveAlpha = geometry.effectiveAlpha(node);
        if (trace && traceable(node)) traceNode("draw", node, "eff=" + effectiveAlpha);
        if (effectiveAlpha <= 0f) return;
        final int width = Math.max(0, node.bounds[2] - node.bounds[0]);
        final int height = Math.max(0, node.bounds[3] - node.bounds[1]);
        if (width == 0 || height == 0) return;
        int save = canvas.save();
        applyNodeCanvasTransform(canvas, node, width, height,
                geometry.stretchScaleX(node), geometry.stretchScaleY(node));
        if ((node.flags & SceneSemantics.FLAG_CLIP_TO_BOUNDS) != 0) {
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

    /**
     * app-owned ViewGroup.dispatchDraw 覆盖绘制（overlay 流）：
     * 该节点子树绘制完后回放 overlay 命令。AOSP 语义里层的 xfermode（如
     * Shimmer 的 SRC_IN）作用在子树内容上，故带宽节点的子树先 saveLayer
     * 隔离成层，overlay 回放后再 restore 合成。
     */
    boolean hasOverlayDraw(SceneNode node) {
        if (node == null) return false;
        int resourceId = node.overlayDrawResourceId();
        return resourceId != 0 && resource(resourceId) != null;
    }

    /** 为带 overlay 流的节点开启子树合成层；返回 save 计数，无 overlay 返回 -1。 */
    int beginOverlayLayer(Canvas canvas, SceneNode node) {
        if (!hasOverlayDraw(node)) return -1;
        final int width = Math.max(0, node.bounds[2] - node.bounds[0]);
        final int height = Math.max(0, node.bounds[3] - node.bounds[1]);
        if (width == 0 || height == 0) return -1;
        if (geometry.effectiveAlpha(node) <= 0f) return -1;
        // saveLayer 使用根画布坐标：必须包含祖先 scale/rotation 与节点自身
        // 变换，否则缩放容器内的 overlay 层会被错误裁剪（只露出层与子树交集）。
        int[] tb = new int[4];
        geometry.transformedBounds(node, width, height, tb);
        RectF bounds = new RectF(tb[0] - 2, tb[1] - 2, tb[2] + 2, tb[3] + 2);
        return canvas.saveLayer(bounds, null);
    }

    void drawOverlay(Canvas canvas, SceneNode node) {
        Drawable drawable = overlayDrawable(node);
        if (drawable == null) return;
        if (geometry.effectiveAlpha(node) <= 0f) return;
        final int width = Math.max(0, node.bounds[2] - node.bounds[0]);
        final int height = Math.max(0, node.bounds[3] - node.bounds[1]);
        if (width == 0 || height == 0) return;
        int save = canvas.save();
        applyNodeCanvasTransform(canvas, node, width, height, 1f, 1f);
        if ((node.flags & SceneSemantics.FLAG_CLIP_TO_BOUNDS) != 0) {
            canvas.clipRect(0, 0, width, height);
        }
        drawable.setBounds(0, 0, width, height);
        drawable.draw(canvas);
        canvas.restoreToCount(save);
    }

    boolean hasForeground(SceneNode node) {
        if (node == null) return false;
        int drawId = node.foregroundDrawResourceId();
        if (drawId != 0 && resource(drawId) != null) return true;
        int specId = node.foregroundSpecResourceId();
        return specId != 0 && resource(specId) != null;
    }

    /** AOSP View.onDrawForeground 的 mForeground Drawable（子树之后绘制）。 */
    void drawForeground(Canvas canvas, SceneNode node) {
        if (node == null || geometry.effectiveAlpha(node) <= 0f) return;
        int width = Math.max(0, node.bounds[2] - node.bounds[0]);
        int height = Math.max(0, node.bounds[3] - node.bounds[1]);
        if (width == 0 || height == 0) return;
        Drawable spec = foregroundSpecDrawable(node);
        Drawable stream = foregroundDrawable(node);
        if (spec == null && stream == null) return;
        int save = canvas.save();
        applyNodeCanvasTransform(canvas, node, width, height, 1f, 1f);
        if ((node.flags & SceneSemantics.FLAG_CLIP_TO_BOUNDS) != 0) {
            canvas.clipRect(0, 0, width, height);
        }
        if (spec != null) {
            applyGuestDrawableState(spec, node);
            spec.setBounds(0, 0, width, height);
            spec.draw(canvas);
        }
        if (stream != null) {
            stream.setBounds(0, 0, width, height);
            stream.draw(canvas);
        }
        canvas.restoreToCount(save);
    }

    private Drawable foregroundSpecDrawable(SceneNode node) {
        int resourceId = node.foregroundSpecResourceId();
        if (resourceId == 0) return null;
        SceneResource encoded = resource(resourceId);
        if (encoded == null) return null;
        long cacheKey = resourceCacheKey(resourceId, encoded.generation);
        Drawable drawable = drawableCache.get(cacheKey);
        if (drawable != null) return drawable;
        if (!SceneResourcePayloads.ensure(encoded)) return null;
        try {
            drawable = SceneDrawableDecoder.decode(encoded.bytes, encoded.bytesOffset, encoded.bytesLength);
        } finally {
            SceneResourcePayloads.releaseTransient(encoded);
        }
        if (drawable == null) {
            markError(node, "foreground drawable decode failed");
            return null;
        }
        drawableCache.put(cacheKey, drawable);
        trimDrawableCacheByBitmapBytes(drawableCache, MAX_DRAWABLE_CACHE, Long.MAX_VALUE);
        return drawable;
    }

    private Drawable foregroundDrawable(SceneNode node) {
        int resourceId = node.foregroundDrawResourceId();
        if (resourceId == 0) return null;
        SceneResource fg = resource(resourceId);
        if (fg == null) return null;
        long cacheKey = resourceCacheKey(resourceId, fg.generation);
        Drawable drawable = foregroundDrawCache.get(cacheKey);
        if (drawable != null) return drawable;
        if (!SceneResourcePayloads.ensure(fg)) return null;
        try {
            drawable = SceneDrawCommandDrawable.decode(fg.bytes, fg.bytesOffset, fg.bytesLength,
                    this::resource, this::bitmapForResource);
        } finally {
            SceneResourcePayloads.releaseTransient(fg);
        }
        if (drawable == null) {
            markError(node, "foreground draw command decode failed");
            return null;
        }
        foregroundDrawCache.put(cacheKey, drawable);
        return drawable;
    }

    private Drawable overlayDrawable(SceneNode node) {
        if (node == null) return null;
        int resourceId = node.overlayDrawResourceId();
        if (resourceId == 0) return null;
        SceneResource overlay = resource(resourceId);
        if (overlay == null) return null;
        long cacheKey = resourceCacheKey(resourceId, overlay.generation);
        Drawable drawable = overlayDrawCache.get(cacheKey);
        if (drawable != null) return drawable;
        if (!SceneResourcePayloads.ensure(overlay)) return null;
        try {
            drawable = SceneDrawCommandDrawable.decode(overlay.bytes, overlay.bytesOffset,
                    overlay.bytesLength, this::resource, this::bitmapForResource);
        } finally {
            SceneResourcePayloads.releaseTransient(overlay);
        }
        if (drawable == null) {
            markError(node, "overlay draw command decode failed");
            return null;
        }
        overlayDrawCache.put(cacheKey, drawable);
        return drawable;
    }

    private boolean isDrawerSurface(SceneNode node, int width, int height) {
        return node.semanticRole == SceneSemantics.SCENE_ROLE_DRAWER;
    }

    void drawNodeBackground(Canvas canvas, SceneNode node) {
        int width = Math.max(0, node.bounds[2] - node.bounds[0]);
        int height = Math.max(0, node.bounds[3] - node.bounds[1]);
        if (width == 0 || height == 0) return;
        int save = canvas.save();
        applyNodeCanvasTransform(canvas, node, width, height,
                geometry.stretchScaleX(node), geometry.stretchScaleY(node));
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

    void syncResources(Map<Integer, SceneResource> previous,
                       Map<Integer, SceneResource> current) {
        Set<Long> liveKeys = new java.util.HashSet<>();
        Set<Long> liveBitmapKeys = new java.util.HashSet<>();
        Set<Long> liveHandles = new java.util.HashSet<>();
        for (SceneResource resource : current.values()) {
            liveKeys.add(resourceCacheKey(resource.resourceId, resource.generation));
            if (resource.contentHash != 0) liveBitmapKeys.add(resource.contentHash);
            if (resource.handle != 0) liveHandles.add(resource.handle);
        }
        for (SceneResource old : previous.values()) {
            SceneResource next = current.get(old.resourceId);
            if (next != null && old.generation == next.generation
                    && sameResourceBytes(old, next)) {
                continue;
            }
            removeResource(resourceCacheKey(old.resourceId, old.generation));
            if (next != null) {
                removeResource(resourceCacheKey(next.resourceId, next.generation));
            }
        }
        com.nestvm.host.scene.codec.SceneResourcePayloads.retainOnly(liveHandles);
        java.util.Iterator<java.util.Map.Entry<Long, Bitmap>> bitmapIt =
                bitmapCache.entrySet().iterator();
        while (bitmapIt.hasNext()) {
            java.util.Map.Entry<Long, Bitmap> entry = bitmapIt.next();
            if (!liveBitmapKeys.contains(entry.getKey())) {
                recycleBitmap(entry.getValue());
                bitmapIt.remove();
            }
        }
        retainDrawableKeys(drawableCache, liveKeys);
        retainDrawableKeys(drawStreamCache, liveKeys);
        retainDrawableKeys(overlayDrawCache, liveKeys);
        retainDrawableKeys(foregroundDrawCache, liveKeys);
    }

    private static boolean sameResourceBytes(SceneResource a, SceneResource b) {
        if (a.bytes == b.bytes && a.bytesOffset == b.bytesOffset
                && a.bytesLength == b.bytesLength) {
            return true;
        }
        if (a.bytesLength != b.bytesLength) return false;
        for (int i = 0; i < a.bytesLength; i++) {
            if (a.bytes[a.bytesOffset + i] != b.bytes[b.bytesOffset + i]) return false;
        }
        return true;
    }

    SceneResource resource(int resourceId) {
        return store.index().resource(resourceId);
    }

    void close() {
        clearCache();
        if (drawableLoader != null) {
            drawableLoader.close();
            drawableLoader = null;
        }
    }

    void clearCache() {
        for (Bitmap bitmap : bitmapCache.values()) recycleBitmap(bitmap);
        for (Bitmap bitmap : guestBitmapCache.values()) recycleBitmap(bitmap);
        bitmapCache.clear();
        clearDrawableMap(drawableCache);
        clearDrawableMap(drawStreamCache);
        clearDrawableMap(overlayDrawCache);
        clearDrawableMap(foregroundDrawCache);
        guestBitmapCache.clear();
        textLayoutCache.clear();
    }

    private static void clearDrawableMap(Map<Long, Drawable> cache) {
        for (Drawable drawable : cache.values()) releaseDrawable(drawable);
        cache.clear();
    }

    private static void retainDrawableKeys(Map<Long, Drawable> cache,
                                           Set<Long> liveKeys) {
        java.util.Iterator<java.util.Map.Entry<Long, Drawable>> it =
                cache.entrySet().iterator();
        while (it.hasNext()) {
            java.util.Map.Entry<Long, Drawable> entry = it.next();
            if (!liveKeys.contains(entry.getKey())) {
                releaseDrawable(entry.getValue());
                it.remove();
            }
        }
    }

    /** 释放 drawable 独占的位图（draw 命令内联像素 / BitmapDrawable / Layer 子项）。 */
    private static void releaseDrawable(Drawable drawable) {
        if (drawable instanceof SceneDrawCommandDrawable) {
            ((SceneDrawCommandDrawable) drawable).releaseOwnedBitmaps();
        } else if (drawable instanceof android.graphics.drawable.BitmapDrawable) {
            Bitmap b = ((android.graphics.drawable.BitmapDrawable) drawable).getBitmap();
            if (b != null && !b.isRecycled()) b.recycle();
        } else if (drawable instanceof android.graphics.drawable.LayerDrawable) {
            android.graphics.drawable.LayerDrawable layer =
                    (android.graphics.drawable.LayerDrawable) drawable;
            for (int i = 0; i < layer.getNumberOfLayers(); i++) {
                releaseDrawable(layer.getDrawable(i));
            }
        }
    }

    private static long drawableBitmapBytes(Drawable drawable) {
        if (drawable instanceof SceneDrawCommandDrawable) {
            return ((SceneDrawCommandDrawable) drawable).ownedBitmapBytes();
        }
        if (drawable instanceof android.graphics.drawable.BitmapDrawable) {
            Bitmap b = ((android.graphics.drawable.BitmapDrawable) drawable).getBitmap();
            return b != null && !b.isRecycled() ? b.getByteCount() : 0;
        }
        if (drawable instanceof android.graphics.drawable.LayerDrawable) {
            long total = 0;
            android.graphics.drawable.LayerDrawable layer =
                    (android.graphics.drawable.LayerDrawable) drawable;
            for (int i = 0; i < layer.getNumberOfLayers(); i++) {
                total += drawableBitmapBytes(layer.getDrawable(i));
            }
            return total;
        }
        return 0;
    }

    /** 字节预算 + 访问顺序 LRU 淘汰 draw 命令流缓存；淘汰时立即回收位图。 */
    private static <K> void trimDrawableCacheByBitmapBytes(
            LinkedHashMap<K, Drawable> cache, int maxEntries, long maxBytes) {
        long bytes = 0;
        for (Drawable d : cache.values()) bytes += drawableBitmapBytes(d);
        Iterator<Map.Entry<K, Drawable>> iterator = cache.entrySet().iterator();
        while (iterator.hasNext()
                && (cache.size() > maxEntries || bytes > maxBytes)) {
            Map.Entry<K, Drawable> entry = iterator.next();
            bytes -= drawableBitmapBytes(entry.getValue());
            releaseDrawable(entry.getValue());
            iterator.remove();
        }
    }

    private static void recycleBitmap(Bitmap bitmap) {
        if (bitmap != null && !bitmap.isRecycled()) {
            bitmap.recycle();
        }
    }

    private void removeResource(long key) {
        recycleBitmap(bitmapCache.remove(key));
        releaseDrawable(drawableCache.remove(key));
        releaseDrawable(drawStreamCache.remove(key));
        releaseDrawable(overlayDrawCache.remove(key));
        releaseDrawable(foregroundDrawCache.remove(key));
    }


    private void drawBackground(Canvas canvas, SceneNode node,
                                int width, int height) {
        Drawable background = null;
        boolean backgroundAttempted = false;
        // guest 编码的简单形状/颜色反映运行时状态（例如 getBackground().setColor
        // 后的动态着色），应优先于原始资源 id 的静态 XML 形状；selector/vector
        // 等复杂 XML 若编码结果不是简单形状，仍回退宿主按 APK 资源表装载。
        Drawable encodedBackground = null;
        if (node.backgroundResourceId != 0) {
            backgroundAttempted = true;
            SceneResource encoded = resource(node.backgroundResourceId);
            if (encoded != null) {
                long cacheKey = resourceCacheKey(
                        node.backgroundResourceId, encoded.generation);
                encodedBackground = drawableCache.get(cacheKey);
                if (encodedBackground == null && SceneResourcePayloads.ensure(encoded)) {
                    try {
                        encodedBackground = SceneDrawableDecoder.decode(encoded.bytes, encoded.bytesOffset, encoded.bytesLength);
                    } finally {
                        SceneResourcePayloads.releaseTransient(encoded);
                    }
                    if (encodedBackground != null) {
                        drawableCache.put(cacheKey, encodedBackground);
                        trimDrawableCacheByBitmapBytes(drawableCache, MAX_DRAWABLE_CACHE, Long.MAX_VALUE);
                    }
                }
            }
        }
        if (encodedBackground instanceof GradientDrawable
                || encodedBackground instanceof android.graphics.drawable.ColorDrawable
                || encodedBackground instanceof android.graphics.drawable.ShapeDrawable) {
            background = encodedBackground;
        } else if (node.guestBackgroundResource != 0 && drawableLoader != null) {
            backgroundAttempted = true;
            background = drawableLoader.load(node.guestBackgroundResource);
        }
        if (background == null && encodedBackground != null) {
            background = encodedBackground;
        }
        if (background == null && backgroundAttempted) {
            markError(node, "canvas background resource failed");
        }
        if (DEBUG_TRACE && traceable(node)) {
            traceNode("bg", node, background == null ? "null" : background.getClass().getSimpleName()
                    + " bounds=" + background.getBounds().toShortString()
                    + " alpha=" + background.getAlpha());
        }
        // 背景色与 Drawable 可以同时存在：DecorView 主题窗口底色位于
        // content 自定义/透明 Drawable 之下时，先铺底色再画 Drawable。
        boolean drawFlatColor = Color.alpha(node.backgroundColor) != 0;
        if (drawFlatColor && background != null) {
            // guest 的 mBackgroundColor 是从 mBackground 同步出来的实心色：
            // 同一背景既有纯色又有 Drawable 时只画一次，半透明色才不会叠两次。
            int solid = 0;
            if (background instanceof ColorDrawable) {
                solid = ((ColorDrawable) background).getColor();
            } else if (background instanceof GradientDrawable) {
                android.content.res.ColorStateList csl =
                        ((GradientDrawable) background).getColor();
                if (csl != null) solid = csl.getDefaultColor();
            }
            if (solid == node.backgroundColor) drawFlatColor = false;
        }
        if (drawFlatColor) {
            paint.setColor(node.backgroundColor);
            paint.setStyle(Paint.Style.FILL);
            canvas.drawRect(0, 0, width, height, paint);
        }
        if (background != null) {
            if (node.backgroundTint != 0) background.setTint(node.backgroundTint);
            applyGuestDrawableState(background, node);
            background.setBounds(0, 0, width, height);
            background.draw(canvas);
        }
    }

    private void drawContent(Canvas canvas, SceneNode node,
                             int width, int height) {
        if (node.semanticRole == SceneSemantics.SCENE_ROLE_SURFACE
                || node.semanticRole == SceneSemantics.SCENE_ROLE_WEB_CONTENT
                || node.semanticRole == SceneSemantics.SCENE_ROLE_MEDIA) {
            if (node.imageResourceId != 0) {
                Bitmap bitmap = imageBitmap(node);
                if (bitmap != null) drawBitmap(canvas, bitmap, node, width, height);
            }
            return;
        }
        // Only CANVAS nodes belong in Canvas bands. A node on the HOST_VIEW
        // path is drawn by its single host adapter, never by the painter.
        if (!node.isCanvasPath()) return;
        SceneResource draw = resource(node.drawResourceId);
        if (DEBUG_TRACE && traceable(node)) {
            Drawable existing = null;
            if (draw != null) {
                long ck = resourceCacheKey(node.drawResourceId, draw.generation);
                existing = drawStreamCache.get(ck);
            }
            traceNode("content", node, "drawRes=" + (draw != null)
                    + " cached=" + (existing == null ? "null" : existing.getClass().getSimpleName()));
        }
        if (draw != null) {
            long cacheKey = resourceCacheKey(node.drawResourceId, draw.generation);
            Drawable drawable = drawStreamCache.get(cacheKey);
            if (drawable == null && SceneResourcePayloads.ensure(draw)) {
                try {
                    drawable = SceneDrawCommandDrawable.decode(draw.bytes, draw.bytesOffset,
                            draw.bytesLength, this::resource, this::bitmapForResource);
                } finally {
                    SceneResourcePayloads.releaseTransient(draw);
                }
                if (drawable == null) {
                    markError(node, "canvas draw command decode failed");
                }
                if (drawable != null) {
                    Drawable replaced = drawStreamCache.put(cacheKey, drawable);
                    if (replaced != null && replaced != drawable) releaseDrawable(replaced);
                    trimDrawableCacheByBitmapBytes(drawStreamCache,
                            MAX_DRAW_STREAM_CACHE, MAX_DRAW_STREAM_BITMAP_BYTES);
                }
            }
            if (drawable != null) {
                drawable.setBounds(0, 0, width, height);
                drawable.draw(canvas);
            }
        }
        if (!node.text.isEmpty()
                && (node.kind == SceneSemantics.NODE_TEXT
                || node.kind == SceneSemantics.NODE_EDITABLE
                || node.kind == SceneSemantics.NODE_GROUP
                || node.kind == SceneSemantics.NODE_DRAW
                || node.semanticRole == SceneSemantics.SCENE_ROLE_TEXT_DISPLAY
                || node.semanticRole == SceneSemantics.SCENE_ROLE_TOOLBAR)) {
            if (node.semanticRole == SceneSemantics.SCENE_ROLE_TOOLBAR
                    && !node.subtitle.isEmpty()) {
                drawToolbarTwoLines(canvas, node, width, height);
            } else {
                paint.setStyle(Paint.Style.FILL);
                drawSceneText(canvas, node, width, height);
            }
        }
        if (node.kind == SceneSemantics.NODE_IMAGE || node.imageResourceId != 0) {
            Bitmap bitmap = imageBitmap(node);
            if (bitmap != null) drawBitmap(canvas, bitmap, node, width, height);
        }
        drawToolbarChrome(canvas, node, width, height);
    }

    /** Toolbar navigation/overflow icons are node presentation, not a global overlay. */
    private void drawToolbarChrome(Canvas canvas, SceneNode node,
                                   int width, int height) {
        if (!node.navIcon && !node.hasMenu) return;
        paint.setStyle(Paint.Style.FILL);
        if (node.navIcon) {
            final float iconBox = height * (24f / 56f);
            final float inset = height * (16f / 56f);
            final float half = iconBox * 0.375f;
            final float barGap = iconBox * 0.25f;
            final float centerX = inset + iconBox * 0.5f;
            final float centerY = height * 0.5f;
            final float stroke = Math.max(2f, iconBox * 0.0834f);
            paint.setColor(node.textColor != 0 ? node.textColor : 0xFF0E3B33);
            for (int bar = -1; bar <= 1; bar++) {
                float y = centerY + bar * barGap;
                canvas.drawRect(centerX - half, y - stroke / 2f,
                        centerX + half, y + stroke / 2f, paint);
            }
        }
        if (node.hasMenu) {
            final float radius = Math.max(2.5f, height * (6f / 168f));
            final float gap = height * (18f / 168f);
            final float cx = width - height * (66.5f / 168f);
            final float cy = height * 0.5f;
            paint.setColor(node.iconTint != 0 ? node.iconTint : 0xFF666666);
            for (int dot = -1; dot <= 1; dot++) {
                canvas.drawCircle(cx, cy + dot * gap, radius, paint);
            }
        }
    }

    /**
     * TextView compound drawables (drawableStart/End/Top/Bottom): draws the
     * guest APK drawable resources and returns the content insets consumed by
     * the icons (+ drawablePadding) so the text lays out in the remaining box.
     */
    private int[] drawCompoundDrawables(Canvas canvas, SceneNode node,
                                        int width, int height,
                                        int padLeft, int padTop,
                                        int padRight, int padBottom) {
        int[] insets = new int[4];
        if (drawableLoader == null) return insets;
        final int[] sides = node.compoundDrawableSide;
        final int contentW = Math.max(1, width - padLeft - padRight);
        final int contentH = Math.max(1, height - padTop - padBottom);
        final int pad = Math.max(0, node.compoundDrawablePadding);
        for (int i = 0; i < 4; i++) {
            final int resId = sides != null && i < sides.length ? sides[i] : 0;
            if (resId == 0) continue;
            Drawable d = drawableLoader.load(resId);
            if (d == null) continue;
            int dw = d.getIntrinsicWidth();
            int dh = d.getIntrinsicHeight();
            if (dw <= 0 || dh <= 0) {
                dw = Math.max(1, Math.round(24f * context.getResources()
                        .getDisplayMetrics().density));
                dh = dw;
            }
            int left, top, right, bottom;
            if (i == 0) { // start (LTR = left)
                left = padLeft;
                top = padTop + (contentH - dh) / 2;
                insets[0] = dw + pad;
            } else if (i == 2) { // end (LTR = right)
                left = width - padRight - dw;
                top = padTop + (contentH - dh) / 2;
                insets[2] = dw + pad;
            } else if (i == 1) { // top
                left = padLeft + (contentW - dw) / 2;
                top = padTop;
                insets[1] = dh + pad;
            } else { // bottom
                left = padLeft + (contentW - dw) / 2;
                top = height - padBottom - dh;
                insets[3] = dh + pad;
            }
            d.setBounds(left, top, left + dw, top + dh);
            applyGuestDrawableState(d, node);
            if (node.compoundDrawableTint != 0) {
                d.setColorFilter(new android.graphics.PorterDuffColorFilter(
                        node.compoundDrawableTint,
                        android.graphics.PorterDuff.Mode.SRC_IN));
            }
            d.draw(canvas);
            if (node.compoundDrawableTint != 0) d.setColorFilter(null);
        }
        return insets;
    }

    private void drawSceneText(Canvas canvas, SceneNode node,
                               int width, int height) {
        final int padLeft = Math.max(0, Math.min(node.padding[0], width - 1));
        final int padRight = Math.max(0, Math.min(node.padding[2], width - 1));
        final int padTop = Math.max(0, Math.min(node.padding[1], height - 1));
        final int padBottom = Math.max(0, Math.min(node.padding[3], height - 1));
        final int[] cdInsets = drawCompoundDrawables(canvas, node, width, height,
                padLeft, padTop, padRight, padBottom);
        final int cdLeft = Math.min(cdInsets[0], Math.max(0, width - padLeft - padRight - 1));
        final int cdRight = Math.min(cdInsets[2], Math.max(0, width - padLeft - padRight - cdLeft - 1));
        final int cdTop = Math.min(cdInsets[1], Math.max(0, height - padTop - padBottom - 1));
        final int cdBottom = Math.min(cdInsets[3], Math.max(0, height - padTop - padBottom - cdTop - 1));
        final int textWidth = Math.max(1, width - padLeft - padRight - cdLeft - cdRight);
        final int textHeight = Math.max(1, height - padTop - padBottom - cdTop - cdBottom);
        final int signature = textLayoutSignature(node, textWidth, textHeight);
        final long cacheKey = node.objectId;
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
            int effectiveStyle = node.textStyle;
            if (effectiveStyle == 0
                    && node.semanticRole == SceneSemantics.SCENE_ROLE_TOOLBAR) {
                effectiveStyle = 4;
            }
            if (effectiveStyle != 0) {
                final int faceStyle = effectiveStyle & 3;
                if ((effectiveStyle & 4) != 0) {
                    textPaint.setTypeface(android.graphics.Typeface.create(
                            "sans-serif-medium", faceStyle));
                } else if ((effectiveStyle & 8) != 0) {
                    textPaint.setTypeface(android.graphics.Typeface.create(
                            "sans-serif-light", faceStyle));
                } else {
                    textPaint.setTypeface(android.graphics.Typeface.create(
                            android.graphics.Typeface.DEFAULT, faceStyle));
                }
            }
            android.graphics.Typeface customFont = customTypeface(node);
            if (customFont != null) textPaint.setTypeface(customFont);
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
        // TextView maxLines 且无 ellipsize 时，StaticLayout 仍会排出后续行；
        // AOSP TextView 只显示前 maxLines 行并裁掉其余行。这里按可见行数
        // 计算实际排版高度用于垂直对齐，并把 clip 收紧到可见行底部，避免
        // 居中时把第二行顶部露出来。
        int layoutHeight = layout.getHeight();
        if (node.textMaxLines > 0 && layout.getLineCount() > node.textMaxLines) {
            int lastLine = Math.min(layout.getLineCount() - 1, node.textMaxLines - 1);
            layoutHeight = Math.max(0, layout.getLineBottom(lastLine) - layout.getLineTop(0));
        }
        int vertical = (node.textGravity >> 4) & 0x7;
        // AOSP TextView.getVerticalOffset 用整数像素位移（高度差 >> 1）；
        // 用 0.5f 会在奇数差值时多出半像素，字形栅格化后整体偏下 1px。
        int top = vertical == 1 ? Math.max(0, textHeight - layoutHeight) / 2
                : vertical == 5 ? Math.max(0, textHeight - layoutHeight) : 0;
        int save = canvas.save();
        // 裁剪按视口高度算；有 maxLines 时只裁掉垂直偏移之后的多余行。
        // 此前直接用 layoutHeight 裁，单行文本在更高按钮里垂直居中后下半
        // 字形被裁掉（Agree 按钮只剩上半截文字）。
        int clipHeight = Math.min(textHeight, top + layoutHeight);
        canvas.clipRect(padLeft + cdLeft, padTop + cdTop,
                padLeft + cdLeft + textWidth, padTop + cdTop + clipHeight);
        canvas.translate(padLeft + cdLeft, padTop + cdTop + top);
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
    private void drawToolbarTwoLines(Canvas canvas, SceneNode node,
                                     int width, int height) {
        final float density = context.getResources() == null ? 3.0f
                : context.getResources().getDisplayMetrics().density;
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

    private static Layout.Alignment textAlignment(SceneNode node) {
        int horizontal = node.textGravity & 0x7;
        return horizontal == 1
                ? Layout.Alignment.ALIGN_CENTER
                : (horizontal & 0x5) == 0x5
                        ? Layout.Alignment.ALIGN_OPPOSITE
                        : Layout.Alignment.ALIGN_NORMAL;
    }

    private static int textLayoutSignature(
            SceneNode node, int width, int height) {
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
        String fontPath = customFontPath(node);
        result = 31 * result + (fontPath == null ? 0 : fontPath.hashCode());
        return result;
    }

    private static String customFontPath(SceneNode node) {
        com.nestvm.host.scene.model.SceneTypedProperty prop =
                node.typedProperties.get(SceneSemantics.PROPERTY_KEY_CUSTOM_FONT);
        if (prop == null) return null;
        String path = prop.stringValue();
        return path.isEmpty() ? null : path;
    }

    private static android.graphics.Typeface customTypeface(SceneNode node) {
        String path = customFontPath(node);
        if (path == null) return null;
        android.graphics.Typeface tf = CUSTOM_TYPEFACES.get(path);
        if (tf == null) {
            try {
                tf = android.graphics.Typeface.createFromFile(path);
            } catch (Throwable ignored) {
                tf = null;
            }
            if (tf != null) CUSTOM_TYPEFACES.put(path, tf);
        }
        return tf;
    }

    private CharSequence spannedText(SceneNode node) {
        if (node.textSpanResourceId == 0) return node.text;
        SceneResource resource = resource(node.textSpanResourceId);
        if (resource == null) return node.text;
        if (!SceneResourcePayloads.ensure(resource) || resource.bytesLength < 4) {
            return node.text;
        }
        try {
            return buildSpannedText(node, resource);
        } finally {
            SceneResourcePayloads.releaseTransient(resource);
        }
    }

    private CharSequence buildSpannedText(SceneNode node, SceneResource resource) {
        SpannableString styled = new SpannableString(node.text);
        ByteBuffer in = ByteBuffer.wrap(resource.bytes, resource.bytesOffset,
                        resource.bytesLength).slice()
                .order(ByteOrder.LITTLE_ENDIAN);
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
                    : type == 7 && value > 0 ? new AbsoluteSizeSpan(value)
                    : type == 8 ? new UnderlineSpan()
                    : null;
            if (span != null && end > start) {
                styled.setSpan(span, start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            }
        }
        return styled;
    }

    // AOSP View.getDrawableState 等价：由场景节点 flags 还原状态集，
    // 供 stateful guest drawable（selector 图标/背景等）按选中·可用·聚焦态选条目。
    private static int guestDrawableStateBits(SceneNode node) {
        int bits = 0;
        if ((node.flags & SceneSemantics.FLAG_ENABLED) != 0) bits |= 1;
        if ((node.flags & SceneSemantics.FLAG_SELECTED) != 0) bits |= 2;
        if ((node.flags & SceneSemantics.FLAG_FOCUSED) != 0) bits |= 4;
        if ((node.flags & SceneSemantics.FLAG_CHECKED) != 0 || node.checked) bits |= 8;
        return bits;
    }

    private static int[] guestDrawableState(SceneNode node) {
        int bits = guestDrawableStateBits(node);
        int[] tmp = new int[4];
        int n = 0;
        if ((bits & 1) != 0) tmp[n++] = android.R.attr.state_enabled;
        if ((bits & 4) != 0) tmp[n++] = android.R.attr.state_focused;
        if ((bits & 2) != 0) tmp[n++] = android.R.attr.state_selected;
        if ((bits & 8) != 0) tmp[n++] = android.R.attr.state_checked;
        return n == 0 ? new int[0] : Arrays.copyOf(tmp, n);
    }

    private static void applyGuestDrawableState(Drawable drawable, SceneNode node) {
        if (drawable != null && drawable.isStateful()) {
            drawable.setState(guestDrawableState(node));
        }
    }

    /** 按资源内容哈希共享解码后的 Bitmap：图片流、draw 命令、节点图片统一命中。 */
    Bitmap bitmapForResource(int resourceId) {
        if (resourceId == 0) return null;
        SceneResource res = resource(resourceId);
        if (res == null) {
            if (DEBUG_TRACE) android.util.Log.i("NestVmBgTrace", "bm-miss rid=" + resourceId + " res=null");
            return null;
        }
        long key = res.contentHash != 0
                ? res.contentHash
                : resourceCacheKey(res.resourceId, res.generation);
        Bitmap bitmap = bitmapCache.get(key);
        if (bitmap != null && !bitmap.isRecycled()) return bitmap;
        bitmap = SceneBitmapCodec.decodeDirect(res);
        if (bitmap == null) {
            if (!SceneResourcePayloads.ensure(res)) return null;
            try {
                bitmap = SceneBitmapCodec.decode(res);
            } finally {
                SceneResourcePayloads.releaseTransient(res);
            }
        }
        if (bitmap != null) {
            trimBitmapCacheForInsert(bitmapCache, MAX_BITMAP_CACHE,
                    MAX_BITMAP_CACHE_BYTES, bitmap.getByteCount());
            bitmapCache.put(key, bitmap);
        }
        return bitmap;
    }

    private Bitmap imageBitmap(SceneNode node) {
        Bitmap bitmap = null;
        boolean imageAttempted = false;
        if (node.imageResourceId != 0) {
            imageAttempted = true;
            bitmap = bitmapForResource(node.imageResourceId);
            if (bitmap != null) return bitmap;
        }
        if (node.guestImageResource != 0 && drawableLoader != null) {
            imageAttempted = true;
            final long guestKey =
                    ((long) node.guestImageResource << 8) | guestDrawableStateBits(node);
            bitmap = guestBitmapCache.get(guestKey);
            if (bitmap != null) return bitmap;
            Drawable drawable = drawableLoader.load(node.guestImageResource);
            if (drawable != null) {
                // AOSP Drawable.setState(view 状态集)：StateListDrawable 按
                // state_selected 等选择命中条目（底部导航选中态实心图标）。
                applyGuestDrawableState(drawable, node);
                int width = drawable.getIntrinsicWidth();
                int height = drawable.getIntrinsicHeight();
                if (width <= 0 || height <= 0) {
                    // Android shape/color drawable 常无 intrinsic 尺寸；按节点
                    // 视觉 bounds 栅格化，避免 1x1 像素被拉伸成纯色块。
                    width = Math.max(1, node.bounds[2] - node.bounds[0]);
                    height = Math.max(1, node.bounds[3] - node.bounds[1]);
                }
                bitmap = Bitmap.createBitmap(
                        Math.max(1, width), Math.max(1, height),
                        Bitmap.Config.ARGB_8888);
                Canvas target = new Canvas(bitmap);
                drawable.setBounds(0, 0, width, height);
                drawable.draw(target);
                trimBitmapCacheForInsert(guestBitmapCache, MAX_BITMAP_CACHE,
                        MAX_GUEST_BITMAP_CACHE_BYTES, bitmap.getByteCount());
                Bitmap replaced = guestBitmapCache.put(guestKey, bitmap);
                if (replaced != null && replaced != bitmap) recycleBitmap(replaced);
                return bitmap;
            }
        }
        if (bitmap == null && imageAttempted) {
            markError(node, "canvas image decode failed");
        }
        if (bitmap == null && DEBUG_TRACE) {
            android.util.Log.i("NestVmBgTrace", "img-miss node=" + node.objectId
                    + " ir=" + node.imageResourceId + " res=" + (resource(node.imageResourceId) != null));
        }
        return bitmap;
    }

    private void drawBitmap(Canvas canvas, Bitmap bitmap, SceneNode node,
                            int width, int height) {
        final int padLeft = Math.max(0, Math.min(node.padding[0], width - 1));
        final int padTop = Math.max(0, Math.min(node.padding[1], height - 1));
        final int padRight = Math.max(0, Math.min(node.padding[2], width - 1));
        final int padBottom = Math.max(0, Math.min(node.padding[3], height - 1));
        final int contentW = Math.max(1, width - padLeft - padRight);
        final int contentH = Math.max(1, height - padTop - padBottom);
        final float sx = contentW / (float) Math.max(1, bitmap.getWidth());
        final float sy = contentH / (float) Math.max(1, bitmap.getHeight());
        boolean tinted = node.imageTint != 0;
        if (tinted) {
            paint.setColorFilter(new android.graphics.PorterDuffColorFilter(
                    node.imageTint, android.graphics.PorterDuff.Mode.SRC_IN));
        }
        canvas.save();
        canvas.translate(padLeft, padTop);
        canvas.clipRect(0, 0, contentW, contentH);
        if (node.imageScaleType == 5 || node.imageScaleType == 6
                || node.imageScaleType == 7) {
            float scale = node.imageScaleType == 7
                    ? Math.min(sx, sy) : Math.max(sx, sy);
            float drawW = bitmap.getWidth() * scale;
            float drawH = bitmap.getHeight() * scale;
            RectF target = new RectF(
                    (contentW - drawW) * 0.5f, (contentH - drawH) * 0.5f,
                    (contentW + drawW) * 0.5f, (contentH + drawH) * 0.5f);
            canvas.drawBitmap(bitmap, null, target, paint);
        } else {
            canvas.drawBitmap(bitmap, null,
                    new RectF(0, 0, contentW, contentH), paint);
        }
        canvas.restore();
        if (tinted) paint.setColorFilter(null);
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

    private static void trimBitmapCacheForInsert(LinkedHashMap<Long, Bitmap> cache,
                                                 int maxEntries, long maxBytes,
                                                 long incomingBytes) {
        long bytes = incomingBytes;
        for (Bitmap bitmap : cache.values()) {
            if (bitmap != null && !bitmap.isRecycled()) bytes += bitmap.getByteCount();
        }
        Iterator<Map.Entry<Long, Bitmap>> iterator = cache.entrySet().iterator();
        while (iterator.hasNext()
                && (cache.size() >= maxEntries || bytes > maxBytes)) {
            Bitmap bitmap = iterator.next().getValue();
            if (bitmap != null && !bitmap.isRecycled()) bytes -= bitmap.getByteCount();
            recycleBitmap(bitmap);
            iterator.remove();
        }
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
