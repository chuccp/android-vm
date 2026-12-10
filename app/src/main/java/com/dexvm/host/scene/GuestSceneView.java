package com.dexvm.host.scene;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.os.SystemClock;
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
import android.util.AttributeSet;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.accessibility.AccessibilityNodeProvider;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.FrameLayout;
import android.widget.TextView;

import com.dexvm.host.NativeBridge;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Generic renderer for Guest-owned View semantics. Ordinary Guest nodes are
 * painted here; this class never creates widgets based on Guest class names.
 */
public final class GuestSceneView extends FrameLayout {
    private static final int MAX_BITMAP_CACHE = 96;
    private static final long MAX_BITMAP_CACHE_BYTES = 32L * 1024L * 1024L;
    private static final int MAX_DRAWABLE_CACHE = 128;
    private static final int MAX_DRAW_STREAM_CACHE = 96;
    private static final int MAX_TEXT_LAYOUT_CACHE = 256;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final Map<Integer, SceneDecoder.Node> nodesById = new HashMap<>();
    private final Map<Integer, List<SceneDecoder.Node>> children = new HashMap<>();
    private final LinkedHashMap<Long, Bitmap> bitmapCache = new LinkedHashMap<>(64, 0.75f, true);
    private final LinkedHashMap<Long, Drawable> drawableCache = new LinkedHashMap<>(64, 0.75f, true);
    private final LinkedHashMap<Long, Drawable> drawStreamCache =
            new LinkedHashMap<>(64, 0.75f, true);
    private final LinkedHashMap<Integer, Bitmap> guestBitmapCache =
            new LinkedHashMap<>(32, 0.75f, true);
    private final LinkedHashMap<Long, TextLayoutCacheEntry> textLayoutCache =
            new LinkedHashMap<>(64, 0.75f, true);
    private final Map<Integer, GuestSurfaceHostView> surfaceViews = new HashMap<>();
    private final List<SceneCanvasBand> renderBands = new ArrayList<>();
    private final List<SceneDecoder.Node> orderedNodes = new ArrayList<>();
    private final GuestAccessibilityBridge accessibility;
    private final SceneAccessibilityAnchor accessibilityAnchor;
    private final GuestAccessibilityBridge anchorAccessibility;
    private SceneDecoder.Frame frame;
    private GuestEditorView editor;
    private GuestSurfaceHostView activePlugin;
    private View popupAnchor;
    private String apkPath;
    private ApkDrawableLoader drawableLoader;
    private int pressedLongObjectId;
    private float downX;
    private float downY;
    private boolean longPressFired;
    private int transientOverscrollX;
    private int transientOverscrollY;
    private long transientOverscrollAt;
    private int renderBandCount;
    private int surfaceProxyCount;
    private boolean renderInterleaved;
    private final Runnable longPress = () -> {
        if (pressedLongObjectId != 0 && !longPressFired) {
            longPressFired = true;
            NativeBridge.nativeDispatchViewLongClick(pressedLongObjectId);
        }
    };
    private boolean hasFirstScene;

    public GuestSceneView(Context context) {
        this(context, null);
    }

    public GuestSceneView(Context context, AttributeSet attrs) {
        super(context, attrs);
        setWillNotDraw(false);
        setClipChildren(false);
        setClipToPadding(false);
        setFocusable(true);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
        setContentDescription("Guest application");
        accessibility = new GuestAccessibilityBridge(this, this);
        accessibilityAnchor = new SceneAccessibilityAnchor(context);
        anchorAccessibility = new GuestAccessibilityBridge(this, accessibilityAnchor);
        addView(accessibilityAnchor, new FrameLayout.LayoutParams(
                LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        setAccessibilityDelegate(new AccessibilityDelegate() {
            @Override
            public AccessibilityNodeProvider getAccessibilityNodeProvider(View host) {
                return accessibility;
            }

            @Override
            public void onInitializeAccessibilityNodeInfo(
                    View host, AccessibilityNodeInfo info) {
                info.setClassName("android.view.ViewGroup");
                info.setPackageName(host.getContext().getPackageName());
                info.setSource(host);
                info.setImportantForAccessibility(true);
                info.setPaneTitle("Guest application");
                accessibility.addRootChildren(info);
            }
        });
    }

    public void setApkPath(String apkPath) {
        if (apkPath != null && apkPath.equals(this.apkPath)) return;
        if (drawableLoader != null) drawableLoader.close();
        this.apkPath = apkPath;
        drawableLoader = apkPath == null ? null : new ApkDrawableLoader(getContext(), apkPath);
        drawableCache.clear();
        drawStreamCache.clear();
        guestBitmapCache.clear();
        rebuildSurfaceViews();
    }

    public boolean setScene(byte[] envelope) {
        if (envelope == null || envelope.length < 16) return false;
        SceneDecoder.Frame decoded;
        SceneDecoder.Patch patch = null;
        int kind = envelope[6] & 0xFF;
        if (kind == 1) {
            decoded = SceneDecoder.decode(envelope);
        } else if (kind == 2) {
            patch = SceneDecoder.decodePatch(envelope);
            decoded = SceneDecoder.applyPatch(frame, patch);
        } else {
            return false;
        }
        if (decoded == null || decoded.layers.isEmpty() || decoded.nodes.isEmpty()) {
            return false;
        }
        Map<Integer, SceneDecoder.Resource> previousResources = frame == null
                ? Collections.emptyMap() : frame.resources;
        frame = decoded;
        syncResourceCaches(previousResources, decoded.resources);
        nodesById.clear();
        children.clear();
        orderedNodes.clear();
        orderedNodes.addAll(frame.nodes);
        for (SceneDecoder.Node node : frame.nodes) {
            nodesById.put(node.objectId, node);
            if (node.parentId != 0xFFFFFFFF) {
                children.computeIfAbsent(node.parentId, key -> new ArrayList<>()).add(node);
            }
        }
        for (List<SceneDecoder.Node> list : children.values()) {
            list.sort(Comparator.comparingInt(node -> node.childIndex));
        }
        frame.layers.sort(Comparator.comparingInt(layer -> layer.zOrder));
        boolean first = !hasFirstScene;
        hasFirstScene = true;
        accessibility.refresh();
        anchorAccessibility.refresh();
        syncEditor();
        rebuildSurfaceViews();
        if (patch != null && !patch.damageRects.isEmpty()) {
            for (int[] damage : patch.damageRects) {
                if (damage[2] > damage[0] && damage[3] > damage[1]) {
                    invalidateBands(new android.graphics.Rect(
                            damage[0], damage[1], damage[2], damage[3]));
                }
            }
        } else if (patch != null && patch.damage[2] > patch.damage[0]
                && patch.damage[3] > patch.damage[1]) {
            invalidateBands(new android.graphics.Rect(
                    patch.damage[0], patch.damage[1],
                    patch.damage[2], patch.damage[3]));
        } else if (patch == null) {
            invalidate();
        }
        sendAccessibilityEvent(first
                ? AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED
                : AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
        return true;
    }

    public boolean hasScene() {
        return hasFirstScene;
    }

    SceneDecoder.Frame sceneFrame() {
        return frame;
    }

    SceneDecoder.Node node(int objectId) {
        return nodesById.get(objectId);
    }

    public List<SceneDecoder.Node> childrenOf(int objectId) {
        List<SceneDecoder.Node> nodes = children.get(objectId);
        return nodes == null ? Collections.emptyList() : nodes;
    }

    public List<SceneDecoder.Node> snapshotNodes() {
        return new ArrayList<>(orderedNodes);
    }

    public boolean isVisible(SceneDecoder.Node node) {
        return effectiveAlpha(node) > 0f;
    }

    public void clearScene() {
        frame = null;
        nodesById.clear();
        children.clear();
        orderedNodes.clear();
        hasFirstScene = false;
        if (editor != null) editor.setVisibility(GONE);
        closeResources();
        invalidate();
    }

    SceneDecoder.Node findByGuestId(int guestViewId) {
        for (SceneDecoder.Node node : orderedNodes) {
            if (node.guestViewId == guestViewId) return node;
        }
        return null;
    }

    public View popupAnchor(int guestViewId) {
        SceneDecoder.Node node = findByGuestId(guestViewId);
        if (node == null) return null;
        if (popupAnchor == null) {
            popupAnchor = new View(getContext());
            popupAnchor.setAlpha(0f);
            addView(popupAnchor);
        }
        positionProxy(popupAnchor, node);
        popupAnchor.bringToFront();
        return popupAnchor;
    }

    public boolean showIme() {
        if (editor == null || editor.boundObjectId() == 0) return false;
        InputMethodManager manager = getContext().getSystemService(InputMethodManager.class);
        return manager != null &&
                manager.showSoftInput(editor, InputMethodManager.SHOW_IMPLICIT);
    }

    public boolean hideIme() {
        if (editor == null) return false;
        InputMethodManager manager = getContext().getSystemService(InputMethodManager.class);
        return manager != null &&
                manager.hideSoftInputFromWindow(editor.getWindowToken(), 0);
    }

    void requestAccessibilityVirtualFocus(int virtualId) {
        invalidate();
    }

    @Override
    public AccessibilityNodeProvider getAccessibilityNodeProvider() {
        return accessibility;
    }

    public int accessibilityQueryCount() {
        return accessibility.queryCount() + anchorAccessibility.queryCount();
    }

    public int renderBandCount() {
        return renderBandCount;
    }

    public int surfaceProxyCount() {
        return surfaceProxyCount;
    }

    public boolean renderInterleaved() {
        return renderInterleaved;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (frame == null) return;
        for (SceneDecoder.Layer layer : frame.layers) {
            if (layer.dim > 0f) {
                int alpha = Math.max(0, Math.min(255, Math.round(layer.dim * 255f)));
                canvas.drawColor(Color.argb(alpha, 0, 0, 0));
            }
        }
    }

    @Override
    protected void dispatchDraw(Canvas canvas) {
        super.dispatchDraw(canvas);
        if (transientOverscrollAt == 0) return;
        long elapsed = SystemClock.uptimeMillis() - transientOverscrollAt;
        if (elapsed >= 220) {
            transientOverscrollAt = 0;
            return;
        }
        drawOverscrollGlow(canvas, getWidth(), getHeight(),
                transientOverscrollX, transientOverscrollY,
                1f - elapsed / 220f);
        postInvalidateOnAnimation();
    }

    private final class SceneCanvasBand extends View {
        private final List<Integer> nodeIds = new ArrayList<>();

        SceneCanvasBand(Context context) {
            super(context);
            setWillNotDraw(false);
            setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        }

        void setNodes(List<Integer> ids) {
            if (nodeIds.equals(ids)) return;
            nodeIds.clear();
            nodeIds.addAll(ids);
            invalidate();
        }

        @Override
        protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            for (Integer id : nodeIds) {
                SceneDecoder.Node node = nodesById.get(id);
                if (node != null) drawNodeFlat(canvas, node);
            }
        }
    }

    private final class SceneAccessibilityAnchor extends TextView {
        SceneAccessibilityAnchor(Context context) {
            super(context);
            setWillNotDraw(false);
            setBackground(null);
            setAlpha(1f);
            setFocusable(false);
            setClickable(false);
            setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
            setContentDescription("Guest application");
            setText("Guest application");
            setTextColor(0x01000000);
            setTextSize(1f);
            setIncludeFontPadding(false);
        }

        @Override
        public AccessibilityNodeProvider getAccessibilityNodeProvider() {
            return anchorAccessibility;
        }

        @Override
        public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
            super.onInitializeAccessibilityNodeInfo(info);
            info.setClassName("android.view.ViewGroup");
            info.setPackageName(getContext().getPackageName());
            info.setSource(accessibilityAnchor);
            info.setImportantForAccessibility(true);
            info.setPaneTitle("Guest application");
            anchorAccessibility.addRootChildren(info);
        }
    }

    private void drawNodeFlat(Canvas canvas, SceneDecoder.Node node) {
        float effectiveAlpha = effectiveAlpha(node);
        if (effectiveAlpha <= 0f) return;
        final int width = Math.max(0, node.bounds[2] - node.bounds[0]);
        final int height = Math.max(0, node.bounds[3] - node.bounds[1]);
        if (width == 0 || height == 0) return;
        int save = canvas.save();
        float[] origin = absoluteOrigin(node);
        canvas.translate(origin[0], origin[1]);
        float scaleX = (float) Math.hypot(node.matrix[0], node.matrix[1]);
        float scaleY = (float) Math.hypot(node.matrix[3], node.matrix[4]);
        float rotation = (float) Math.toDegrees(Math.atan2(node.matrix[1], node.matrix[0]));
        if (rotation != 0f) canvas.rotate(rotation);
        if (scaleX != 1f || scaleY != 1f) canvas.scale(scaleX, scaleY);
        if ((node.flags & SceneDecoder.FLAG_CLIP_TO_BOUNDS) != 0) {
            canvas.clipRect(0, 0, width, height);
        }
        int alpha = Math.max(0, Math.min(255, Math.round(effectiveAlpha * 255f)));
        int layer = alpha < 255
                ? canvas.saveLayerAlpha(0, 0, width, height, alpha)
                : canvas.save();
        drawBackground(canvas, node, width, height);
        drawContent(canvas, node, width, height);
        drawOverscroll(canvas, node, width, height);
        canvas.restoreToCount(layer);
        canvas.restoreToCount(save);
    }

    private float effectiveAlpha(SceneDecoder.Node node) {
        float alpha = 1f;
        SceneDecoder.Node current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if ((current.flags & SceneDecoder.FLAG_VISIBLE) == 0) return 0f;
            alpha *= Math.max(0f, Math.min(1f, current.alpha));
            if (current.parentId == 0xFFFFFFFF) break;
            current = node(current.parentId);
        }
        return alpha;
    }

    private void drawOverscroll(Canvas canvas, SceneDecoder.Node node,
                                int width, int height) {
        drawOverscrollGlow(canvas, width, height,
                node.overscroll[0], node.overscroll[1], 1f);
    }

    private void drawOverscrollGlow(Canvas canvas, int width, int height,
                                    int overscrollX, int overscrollY,
                                    float alphaMultiplier) {
        if (overscrollX == 0 && overscrollY == 0) return;
        Paint glow = new Paint(Paint.ANTI_ALIAS_FLAG);
        int strength = Math.min(180,
                Math.round(180f * Math.max(Math.abs(overscrollX), Math.abs(overscrollY)) / 48f));
        strength = Math.max(32, strength);
        strength = Math.max(0, Math.min(255,
                Math.round(strength * Math.max(0f, Math.min(1f, alphaMultiplier)))));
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

    private void drawBackground(Canvas canvas, SceneDecoder.Node node, int width, int height) {
        Drawable background = null;
        if (node.backgroundResourceId != 0) {
            long cacheKey = resourceCacheKey(node.backgroundResourceId, node.generation);
            background = drawableCache.get(cacheKey);
            if (background == null) {
                SceneDecoder.Resource encoded = resource(node.backgroundResourceId);
                background = encoded == null ? null
                        : SceneDrawableDecoder.decode(encoded.bytes);
                if (background != null) {
                    drawableCache.put(cacheKey, background);
                    trimMap(drawableCache, MAX_DRAWABLE_CACHE);
                }
            }
        }
        if (background == null && node.guestBackgroundResource != 0 && drawableLoader != null) {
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

    private void drawContent(Canvas canvas, SceneDecoder.Node node, int width, int height) {
        if (node.kind == SceneDecoder.NODE_SURFACE || node.kind == SceneDecoder.NODE_PLUGIN) {
            if (node.imageResourceId != 0) {
                Bitmap bitmap = imageBitmap(node);
                if (bitmap != null) drawBitmap(canvas, bitmap, node, width, height);
            }
            return;
        }
        SceneDecoder.Resource draw = resource(node.drawResourceId);
        if (draw != null) {
            long cacheKey = resourceCacheKey(node.drawResourceId, node.generation);
            Drawable drawable = drawStreamCache.get(cacheKey);
            if (drawable == null) {
                drawable = HostGuestCanvasDrawable.decode(draw.bytes);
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
        if (!node.text.isEmpty()
                && (node.kind == SceneDecoder.NODE_TEXT
                || node.kind == SceneDecoder.NODE_EDITABLE)) {
            if (editor != null && editor.boundObjectId() == node.objectId) return;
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
            textPaint.setTextSize(node.textSize > 0f ? node.textSize
                    : Math.max(12f, height * 0.7f));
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
                            node.lineSpacingMultiplier <= 0f ? 1f
                                    : node.lineSpacingMultiplier);
            if (node.textMaxLines > 0) builder.setMaxLines(node.textMaxLines);
            if (node.textEllipsize >= 0) {
                TextUtils.TruncateAt[] values = TextUtils.TruncateAt.values();
                builder.setEllipsize(values[Math.max(0,
                        Math.min(node.textEllipsize, values.length - 1))]);
            }
            layout = builder.build();
            textLayoutCache.put(cacheKey, new TextLayoutCacheEntry(signature, layout));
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

    private static Layout.Alignment textAlignment(SceneDecoder.Node node) {
        int horizontal = node.textGravity & 0x7;
        return horizontal == 1
                ? Layout.Alignment.ALIGN_CENTER
                : (horizontal & 0x5) == 0x5 ? Layout.Alignment.ALIGN_OPPOSITE
                : Layout.Alignment.ALIGN_NORMAL;
    }

    private static int textLayoutSignature(SceneDecoder.Node node, int width, int height) {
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
        SceneDecoder.Resource resource = resource(node.textSpanResourceId);
        if (resource == null || resource.bytes == null || resource.bytes.length < 4) {
            return node.text;
        }
        SpannableString styled = new SpannableString(node.text);
        ByteBuffer in = ByteBuffer.wrap(resource.bytes).order(ByteOrder.LITTLE_ENDIAN);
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
            bitmap = decodeBitmap(resource(node.imageResourceId));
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
                bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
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
            float scale = node.imageScaleType == 7 ? Math.min(sx, sy) : Math.max(sx, sy);
            float drawW = bitmap.getWidth() * scale;
            float drawH = bitmap.getHeight() * scale;
            RectF target = new RectF((width - drawW) * 0.5f, (height - drawH) * 0.5f,
                    (width + drawW) * 0.5f, (height + drawH) * 0.5f);
            canvas.save();
            canvas.clipRect(0, 0, width, height);
            canvas.drawBitmap(bitmap, null, target, paint);
            canvas.restore();
            return;
        }
        canvas.drawBitmap(bitmap, null, new RectF(0, 0, width, height), paint);
    }

    private static Matrix matrix(float[] values) {
        Matrix matrix = new Matrix();
        matrix.setValues(new float[]{
                values[0], values[1], values[2],
                values[3], values[4], values[5],
                0f, 0f, 1f
        });
        return matrix;
    }

    private SceneDecoder.Resource resource(int id) {
        return frame == null ? null : frame.resources.get(id);
    }

    private static long resourceCacheKey(int resourceId, int generation) {
        return ((long) generation << 32) | (resourceId & 0xFFFFFFFFL);
    }

    private void syncResourceCaches(Map<Integer, SceneDecoder.Resource> previous,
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
            long oldKey = resourceCacheKey(old.resourceId, old.generation);
            bitmapCache.remove(oldKey);
            drawableCache.remove(oldKey);
            drawStreamCache.remove(oldKey);
            if (next != null) {
                long nextKey = resourceCacheKey(next.resourceId, next.generation);
                bitmapCache.remove(nextKey);
                drawableCache.remove(nextKey);
                drawStreamCache.remove(nextKey);
            }
        }
        bitmapCache.keySet().removeIf(key -> !liveKeys.contains(key));
        drawableCache.keySet().removeIf(key -> !liveKeys.contains(key));
        drawStreamCache.keySet().removeIf(key -> !liveKeys.contains(key));
        if (changed) textLayoutCache.clear();
    }

    private static <K, V> void trimMap(LinkedHashMap<K, V> cache, int maxEntries) {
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

    private static final class TextLayoutCacheEntry {
        final int signature;
        final StaticLayout layout;

        TextLayoutCacheEntry(int signature, StaticLayout layout) {
            this.signature = signature;
            this.layout = layout;
        }
    }

    private static Bitmap decodeBitmap(SceneDecoder.Resource resource) {
        if (resource == null || resource.bytes == null) return null;
        if (resource.kind == 3) {
            return BitmapFactory.decodeByteArray(resource.bytes, 0, resource.bytes.length);
        }
        if (resource.kind != 2 || resource.bytes.length < 8) return null;
        ByteBuffer in = ByteBuffer.wrap(resource.bytes).order(ByteOrder.LITTLE_ENDIAN);
        int width = in.getInt();
        int height = in.getInt();
        if (width <= 0 || height <= 0 || (long) width * height > 16_777_216L) return null;
        int count = width * height;
        if (in.remaining() < count * 4L) return null;
        int[] pixels = new int[count];
        for (int i = 0; i < count; i++) pixels[i] = in.getInt();
        Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        bitmap.setPixels(pixels, 0, width, 0, 0, width, height);
        return bitmap;
    }

    @Override
    public boolean onInterceptTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        if (activePlugin != null) {
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                activePlugin = null;
            }
            return false;
        }
        if (action == MotionEvent.ACTION_DOWN) {
            SceneDecoder.Node hit = hitTest(event.getX(), event.getY());
            if (hit != null
                    && (hit.kind == SceneDecoder.NODE_PLUGIN
                    || hit.kind == SceneDecoder.NODE_SURFACE)) {
                GuestSurfaceHostView plugin = proxyVisible(hit)
                        ? surfaceViews.get(hit.objectId) : null;
                if (plugin != null) {
                    activePlugin = plugin;
                    return false;
                }
            }
        }
        if (editor != null && editor.getVisibility() == VISIBLE) {
            float x = event.getX();
            float y = event.getY();
            float left = editor.getLeft() + editor.getTranslationX();
            float top = editor.getTop() + editor.getTranslationY();
            if (x >= left && y >= top && x < left + editor.getWidth()
                    && y < top + editor.getHeight()) {
                return false;
            }
        }
        return true;
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (frame == null) return false;
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_MOVE) {
            float dx = event.getX() - downX;
            float dy = event.getY() - downY;
            int slop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
            if (dx * dx + dy * dy > slop * slop) {
                removeCallbacks(longPress);
                pressedLongObjectId = 0;
            }
        }
        if (action == MotionEvent.ACTION_DOWN) {
            downX = event.getX();
            downY = event.getY();
            longPressFired = false;
            for (int i = frame.layers.size() - 1; i >= 0; i--) {
                SceneDecoder.Node root = node(frame.layers.get(i).rootId);
                SceneDecoder.Node hit = root == null ? null
                        : hitNode(root, new Matrix(), event.getX(), event.getY());
                if (hit != null) {
                    if ((hit.flags & SceneDecoder.FLAG_EDITABLE) != 0) {
                        NativeBridge.nativeDispatchViewFocus(hit.objectId, true);
                        focusEditor(hit);
                    }
                    if ((hit.flags & SceneDecoder.FLAG_LONG_CLICKABLE) != 0) {
                        pressedLongObjectId = hit.objectId;
                        postDelayed(longPress,
                                ViewConfiguration.getLongPressTimeout());
                    }
                    break;
                }
            }
        } else if (action == MotionEvent.ACTION_UP
                || action == MotionEvent.ACTION_CANCEL) {
            removeCallbacks(longPress);
            pressedLongObjectId = 0;
        }
        dispatchRawTouch(event);
        performClick();
        return true;
    }

    @Override
    public boolean onGenericMotionEvent(MotionEvent event) {
        if (frame == null) return false;
        float[] axes = new float[64];
        for (int axis = 0; axis < axes.length; axis++) {
            axes[axis] = event.getAxisValue(axis);
        }
        NativeBridge.nativeDispatchGenericMotion(
                event.getAction(), event.getDownTime(), event.getEventTime(), axes,
                event.getMetaState(), event.getSource(), event.getFlags());
        return true;
    }

    private void dispatchRawTouch(MotionEvent event) {
        int count = Math.min(16, event.getPointerCount());
        float[] xs = new float[count];
        float[] ys = new float[count];
        int[] ids = new int[count];
        for (int i = 0; i < count; i++) {
            xs[i] = event.getX(i);
            ys[i] = event.getY(i);
            ids[i] = event.getPointerId(i);
        }
        NativeBridge.nativeDispatchTouch(event.getAction(), count,
                event.getDownTime(), event.getEventTime(), xs, ys, ids,
                event.getMetaState(), event.getSource(), event.getFlags());
        postDelayed(this::captureTransientOverscroll, 8);
        postDelayed(this::captureTransientOverscroll, 32);
    }

    private void captureTransientOverscroll() {
        int[] overscroll = NativeBridge.nativeTakeOverscroll();
        if (overscroll == null || overscroll.length < 3) return;
        transientOverscrollX = overscroll[1];
        transientOverscrollY = overscroll[2];
        transientOverscrollAt = SystemClock.uptimeMillis();
        invalidate();
    }

    @Override
    public boolean performClick() {
        super.performClick();
        return true;
    }

    private SceneDecoder.Node hitTest(float x, float y) {
        if (frame == null) return null;
        for (int i = frame.layers.size() - 1; i >= 0; i--) {
            SceneDecoder.Node root = node(frame.layers.get(i).rootId);
            SceneDecoder.Node hit = root == null ? null
                    : hitNode(root, new Matrix(), x, y);
            if (hit != null) return hit;
        }
        return null;
    }

    private SceneDecoder.Node hitNode(SceneDecoder.Node node, Matrix parentMatrix,
                                      float x, float y) {
        if (!isVisible(node)) return null;
        Matrix matrix = new Matrix(parentMatrix);
        matrix.postConcat(matrix(node.matrix));
        matrix.postTranslate(node.bounds[0], node.bounds[1]);
        Matrix inverse = new Matrix();
        if (!matrix.invert(inverse)) return null;
        float[] point = {x, y};
        inverse.mapPoints(point);
        boolean contains = point[0] >= 0 && point[1] >= 0
                && point[0] < node.bounds[2] - node.bounds[0]
                && point[1] < node.bounds[3] - node.bounds[1];
        if (!contains) return null;
        List<SceneDecoder.Node> childNodes = children.get(node.objectId);
        if (childNodes != null) {
            for (int i = childNodes.size() - 1; i >= 0; i--) {
                SceneDecoder.Node hit = hitNode(childNodes.get(i), matrix, x, y);
                if (hit != null) return hit;
            }
        }
        return node;
    }

    private void syncEditor() {
        SceneDecoder.Node target = null;
        if (frame != null) {
            for (SceneDecoder.Node node : frame.nodes) {
                if ((node.flags & SceneDecoder.FLAG_EDITABLE) != 0
                        && (node.flags & SceneDecoder.FLAG_FOCUSED) != 0) {
                    target = node;
                    break;
                }
            }
        }
        if (target == null) {
            if (editor != null) editor.setVisibility(GONE);
            return;
        }
        focusEditor(target);
    }

    private void focusEditor(SceneDecoder.Node node) {
        if (editor == null) {
            editor = new GuestEditorView(getContext(), new GuestEditorView.Listener() {
                @Override
                public void onTextChanged(int objectId, String text, int selectionStart,
                                          int selectionEnd, int eventKind) {
                    NativeBridge.nativeDispatchImeText(objectId, text, selectionStart,
                            selectionEnd, eventKind);
                }

                @Override
                public void onEditorAction(int objectId, int actionId) {
                    NativeBridge.nativeDispatchImeAction(objectId, actionId);
                }
            });
            addView(editor, new FrameLayout.LayoutParams(1, 1));
        }
        boolean focused = (node.flags & SceneDecoder.FLAG_FOCUSED) != 0;
        editor.bind(node.objectId, node.text, node.inputType, focused);
        editor.setVisibility(VISIBLE);
        positionProxy(editor, node);
        editor.bringToFront();
        if (focused) showIme();
    }

    private void rebuildSurfaceViews() {
        if (frame == null) return;
        Map<Integer, SceneDecoder.Node> wanted = new HashMap<>();
        for (SceneDecoder.Node node : frame.nodes) {
            if (node.kind == SceneDecoder.NODE_SURFACE
                    || node.kind == SceneDecoder.NODE_PLUGIN
                    || node.guestSurfaceId != 0) {
                wanted.put(node.objectId, node);
            }
        }
        for (Integer id : new ArrayList<>(surfaceViews.keySet())) {
            if (wanted.containsKey(id)) continue;
            GuestSurfaceHostView view = surfaceViews.remove(id);
            if (view != null) {
                removeView(view);
                view.unbind();
            }
        }
        for (SceneDecoder.Node node : wanted.values()) {
            GuestSurfaceHostView view = surfaceViews.get(node.objectId);
            if (view == null) {
                view = new GuestSurfaceHostView(getContext(), apkPath);
                surfaceViews.put(node.objectId, view);
                addView(view);
            }
            view.bind(node);
            positionProxy(view, node);
        }
        rebuildRenderBands(wanted);
        if (popupAnchor != null) popupAnchor.bringToFront();
        if (editor != null && editor.getVisibility() == VISIBLE) editor.bringToFront();
        accessibilityAnchor.bringToFront();
    }

    private void rebuildRenderBands(Map<Integer, SceneDecoder.Node> proxyNodes) {
        final class RenderItem {
            final int nodeId;
            final View proxy;
            final long z;
            final int order;

            RenderItem(int nodeId, View proxy, long z, int order) {
                this.nodeId = nodeId;
                this.proxy = proxy;
                this.z = z;
                this.order = order;
            }
        }

        List<RenderItem> items = new ArrayList<>();
        for (int index = 0; index < frame.nodes.size(); index++) {
            SceneDecoder.Node node = frame.nodes.get(index);
            View proxy = proxyNodes.containsKey(node.objectId) && proxyVisible(node)
                    ? surfaceViews.get(node.objectId) : null;
            items.add(new RenderItem(node.objectId, proxy, effectiveZ(node), index));
        }
        items.sort((left, right) -> {
            int byZ = Long.compare(left.z, right.z);
            return byZ != 0 ? byZ : Integer.compare(left.order, right.order);
        });

        List<Object> sequence = new ArrayList<>();
        List<Integer> current = new ArrayList<>();
        for (RenderItem item : items) {
            current.add(item.nodeId);
            if (item.proxy != null) {
                sequence.add(new ArrayList<>(current));
                current.clear();
                sequence.add(item.proxy);
            }
        }
        if (!current.isEmpty()) sequence.add(current);

        int bandCount = 0;
        int proxyCount = 0;
        boolean sawBand = false;
        boolean sawProxy = false;
        boolean interleaved = false;
        for (Object item : sequence) {
            if (item instanceof List) {
                bandCount++;
                if (sawProxy) interleaved = true;
                sawBand = true;
            } else {
                proxyCount++;
                if (sawBand) interleaved = true;
                sawProxy = true;
            }
        }
        renderBandCount = bandCount;
        surfaceProxyCount = proxyCount;
        renderInterleaved = interleaved;

        while (renderBands.size() < bandCount) {
            SceneCanvasBand band = new SceneCanvasBand(getContext());
            renderBands.add(band);
            addView(band, new FrameLayout.LayoutParams(
                    LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        }
        while (renderBands.size() > bandCount) {
            SceneCanvasBand band = renderBands.remove(renderBands.size() - 1);
            removeView(band);
        }
        int bandIndex = 0;
        for (Object item : sequence) {
            if (item instanceof List) {
                @SuppressWarnings("unchecked")
                List<Integer> nodes = (List<Integer>) item;
                renderBands.get(bandIndex++).setNodes(nodes);
            }
        }

        List<View> orderedChildren = new ArrayList<>();
        bandIndex = 0;
        for (Object item : sequence) {
            orderedChildren.add(item instanceof List
                    ? renderBands.get(bandIndex++) : (View) item);
        }
        for (View child : orderedChildren) child.bringToFront();
    }

    private boolean proxyVisible(SceneDecoder.Node node) {
        return node != null
                && (node.surfaceExternalActive || GuestSurfaceHostView.usesPlatformContent(node));
    }

    private void invalidateBands(android.graphics.Rect damage) {
        if (damage == null) return;
        for (SceneCanvasBand band : renderBands) band.invalidate(damage);
        invalidate(damage);
    }

    private long effectiveZ(SceneDecoder.Node node) {
        long z = 0;
        SceneDecoder.Node current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            z += Math.round((current.zOrder + current.elevation) * 1000f);
            if (current.parentId == 0xFFFFFFFF) break;
            current = node(current.parentId);
        }
        if (frame != null) {
            for (SceneDecoder.Layer layer : frame.layers) {
                if (layer.layerId == node.layerId) {
                    z += (long) layer.zOrder * 1_000_000L;
                    break;
                }
            }
        }
        return z;
    }

    private void positionProxy(View view, SceneDecoder.Node node) {
        int width = Math.max(1, node.bounds[2] - node.bounds[0]);
        int height = Math.max(1, node.bounds[3] - node.bounds[1]);
        float[] origin = absoluteOrigin(node);
        FrameLayout.LayoutParams params = new FrameLayout.LayoutParams(width, height);
        params.leftMargin = Math.round(origin[0]);
        params.topMargin = Math.round(origin[1]);
        view.setLayoutParams(params);
        view.setPivotX(0f);
        view.setPivotY(0f);
        view.setScaleX((float) Math.hypot(node.matrix[0], node.matrix[3]));
        view.setScaleY((float) Math.hypot(node.matrix[1], node.matrix[4]));
        view.setRotation((float) Math.toDegrees(Math.atan2(node.matrix[3], node.matrix[0])));
    }

    private float[] absoluteOrigin(SceneDecoder.Node node) {
        float x = 0f;
        float y = 0f;
        List<SceneDecoder.Node> chain = new ArrayList<>();
        SceneDecoder.Node current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            chain.add(current);
            if (current.parentId == 0xFFFFFFFF) break;
            current = node(current.parentId);
        }
        for (int i = chain.size() - 1; i >= 0; i--) {
            SceneDecoder.Node part = chain.get(i);
            float nextX = part.matrix[0] * x + part.matrix[2] * y + part.matrix[4]
                    + part.bounds[0];
            float nextY = part.matrix[1] * x + part.matrix[3] * y + part.matrix[5]
                    + part.bounds[1];
            x = nextX;
            y = nextY;
        }
        return new float[]{x, y};
    }

    @Override
    protected void onDetachedFromWindow() {
        closeResources();
        super.onDetachedFromWindow();
    }

    void closeResources() {
        if (editor != null) {
            removeView(editor);
            editor = null;
        }
        for (GuestSurfaceHostView view : surfaceViews.values()) view.unbind();
        surfaceViews.clear();
        bitmapCache.clear();
        drawableCache.clear();
        drawStreamCache.clear();
        guestBitmapCache.clear();
        textLayoutCache.clear();
        if (drawableLoader != null) drawableLoader.close();
        drawableLoader = null;
    }
}
