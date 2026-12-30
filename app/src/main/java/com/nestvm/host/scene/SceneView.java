package com.nestvm.host.scene;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.RippleDrawable;
import android.os.SystemClock;
import android.util.AttributeSet;
import android.view.ContextThemeWrapper;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.widget.FrameLayout;
import android.widget.TextView;

import com.nestvm.host.scene.accessibility.AccessibilityAdapter;
import com.nestvm.host.scene.adapter.ActionAdapter;
import com.nestvm.host.scene.adapter.CollectionAdapter;
import com.nestvm.host.scene.adapter.ContainerAdapter;
import com.nestvm.host.scene.adapter.EditableAdapter;
import com.nestvm.host.scene.adapter.HostViewBinder;
import com.nestvm.host.scene.adapter.HostWidgetAdapterRegistry;
import com.nestvm.host.scene.adapter.ImageAdapter;
import com.nestvm.host.scene.adapter.MediaAdapter;
import com.nestvm.host.scene.adapter.RangeAdapter;
import com.nestvm.host.scene.adapter.SceneAdapterEnvironment;
import com.nestvm.host.scene.adapter.SurfaceAdapter;
import com.nestvm.host.scene.adapter.TextAdapter;
import com.nestvm.host.scene.adapter.ToggleAdapter;
import com.nestvm.host.scene.adapter.ToolbarAdapter;
import com.nestvm.host.scene.adapter.WebContentAdapter;
import com.nestvm.host.scene.codec.SceneCodec;
import com.nestvm.host.scene.controller.EditorController;
import com.nestvm.host.scene.controller.DrawerController;
import com.nestvm.host.scene.controller.InputRouter;
import com.nestvm.host.scene.controller.OverlayController;
import com.nestvm.host.scene.controller.PressFeedbackHost;
import com.nestvm.host.scene.controller.SurfaceController;
import com.nestvm.host.scene.controller.ViewportController;
import com.nestvm.host.scene.diagnostics.SceneDiagnostics;
import com.nestvm.host.scene.geometry.SceneClipResolver;
import com.nestvm.host.scene.geometry.SceneGeometry;
import com.nestvm.host.scene.geometry.SceneHitTester;
import com.nestvm.host.scene.model.SceneCommittedEvent;
import com.nestvm.host.scene.model.SceneFrame;
import com.nestvm.host.scene.model.SceneLayer;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.ScenePatch;
import com.nestvm.host.scene.model.SceneResource;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;
import com.nestvm.host.scene.paint.ScenePainter;
import com.nestvm.host.R;

import java.io.File;
import java.util.Collections;
import java.util.List;
import java.util.Map;

/**
 * Composition root for the host Scene runtime. It owns no node index, Scene
 * decoding, widget property sync, overlay inference, scroll algorithm or
 * gesture recognition: those live in the codec/model/geometry/painter/adapter/
 * controller components and are only wired together here.
 */
public final class SceneView extends FrameLayout implements PressFeedbackHost {
    private static final int[] PRESSED_STATE = {
            android.R.attr.state_enabled, android.R.attr.state_pressed};
    private static final int[] ENABLED_STATE = {android.R.attr.state_enabled};
    private static final int PRESS_RIPPLE_COLOR = 0x33000000;
    private final SceneStore store = new SceneStore();
    private final SceneDiagnostics diagnostics = new SceneDiagnostics();
    private final HostWidgetAdapterRegistry registry = new HostWidgetAdapterRegistry();
    private final ViewportController viewport;
    private final DrawerController drawers;
    private final SceneGeometry geometry;
    private final OverlayController overlay;
    private final SceneClipResolver clips;
    private final SceneAdapterEnvironment adapterEnvironment;
    private final EditorController editor;
    private final HostViewBinder hostViews;
    private final SurfaceController surfaces;
    private final ScenePainter painter;
    private final SceneHitTester hitTester;
    private final InputRouter inputRouter;
    private final AccessibilityAdapter accessibility;
    private final SceneAccessibilityAnchor accessibilityAnchor;
    private final AccessibilityAdapter anchorAccessibility;

    private View popupAnchor;
    private String apkPath;
    private boolean hasFirstScene;
    private RippleDrawable pressRipple;
    private final Drawable.Callback pressRippleCallback = new Drawable.Callback() {
        @Override
        public void invalidateDrawable(Drawable who) {
            invalidate();
        }

        @Override
        public void scheduleDrawable(Drawable who, Runnable what, long when) {
            postDelayed(what, Math.max(0L, when - SystemClock.uptimeMillis()));
        }

        @Override
        public void unscheduleDrawable(Drawable who, Runnable what) {
            removeCallbacks(what);
        }
    };

    public SceneView(Context context) {
        this(context, null);
    }

    public SceneView(Context context, AttributeSet attrs) {
        super(context, attrs);
        setWillNotDraw(false);
        setClipChildren(false);
        setClipToPadding(false);
        setFocusable(true);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
        setContentDescription("Guest application");
        diagnostics.setProbeEnabled(new File(
                context.getFilesDir(), "host_scene_probe").exists());

        viewport = new ViewportController(context, store, new ViewportController.Listener() {
            @Override
            public void onViewportChanged() {
                handleViewportChanged();
            }

            @Override
            public void postFrame(Runnable runnable) {
                postOnAnimation(runnable);
            }
        });
        geometry = new SceneGeometry(store, viewport);
        overlay = new OverlayController(store, geometry);
        drawers = new DrawerController(geometry, overlay,
                new DrawerController.Listener() {
                    @Override
                    public void onDrawerPresentationChanged() {
                        handleViewportChanged();
                    }

                    @Override
                    public void postFrame(Runnable runnable) {
                        postOnAnimation(runnable);
                    }
                });
        clips = new SceneClipResolver(geometry, overlay);
        adapterEnvironment = new SceneAdapterEnvironment(store, () -> apkPath);
        registerAdapters();
        editor = new EditorController(context, this, store, geometry);
        Context widgetContext = new ContextThemeWrapper(
                context, R.style.GuestUiTheme);
        hostViews = new HostViewBinder(this, widgetContext, store, geometry, clips, overlay,
                editor, registry, diagnostics);
        surfaces = new SurfaceController(this, store, geometry, clips,
                registry, diagnostics);
        hitTester = new SceneHitTester(store, geometry);
        painter = new ScenePainter(context, this, store, geometry, clips,
                overlay, viewport, hostViews, surfaces, editor, diagnostics);
        inputRouter = new InputRouter(this, store, geometry, hitTester, overlay,
                viewport, editor, surfaces, hostViews, diagnostics, drawers);
        editor.setFocusInvalidator(new EditorController.FocusInvalidator() {
            @Override
            public void clearFocus(int objectId) {
                inputRouter.semanticFocus(objectId, false);
            }
        });
        editor.setImeListener(new EditorController.ImeListener() {
            @Override
            public void onTextChanged(int objectId, String text,
                                      int selectionStart, int selectionEnd,
                                      int eventKind) {
                inputRouter.onImeText(objectId, text, selectionStart,
                        selectionEnd, eventKind);
            }

            @Override
            public void onEditorAction(int objectId, int actionId) {
                inputRouter.onImeAction(objectId, actionId);
            }
        });

        accessibility = new AccessibilityAdapter(this, this);
        accessibilityAnchor = new SceneAccessibilityAnchor(context);
        anchorAccessibility = new AccessibilityAdapter(this, accessibilityAnchor);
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
                info.setEnabled(host.isEnabled());
                info.setVisibleToUser(host.isShown());
                info.setFocusable(host.isFocusable());
                info.setClickable(host.isClickable());
                info.setPaneTitle("Guest application");
                accessibility.addRootChildren(info);
            }
        });
    }

    private void registerAdapters() {
        registry.register(0, new TextAdapter(adapterEnvironment));
        registry.register(0, new EditableAdapter(adapterEnvironment));
        registry.register(0, new ActionAdapter(adapterEnvironment));
        registry.register(0, new ToggleAdapter(adapterEnvironment));
        registry.register(0, new RangeAdapter(adapterEnvironment));
        registry.register(0, new CollectionAdapter(adapterEnvironment));
        registry.register(0, new ToolbarAdapter(adapterEnvironment));
        registry.register(0, new ImageAdapter(adapterEnvironment));
        registry.register(0, new ContainerAdapter(adapterEnvironment));
        registry.register(0, new SurfaceAdapter(adapterEnvironment));
        registry.register(0, new WebContentAdapter(adapterEnvironment));
        registry.register(0, new MediaAdapter(adapterEnvironment));
    }

    public void setApkPath(String apkPath) {
        if (apkPath != null && apkPath.equals(this.apkPath)) return;
        this.apkPath = apkPath;
        painter.setApkPath(apkPath);
        adapterEnvironment.close();
        hostViews.releaseAll();
        surfaces.releaseAll();
        if (store.frame() != null) {
            hostViews.sync();
            surfaces.sync();
            painter.rebuild();
            bringOverlaysToFront();
            invalidate();
        }
    }

    public boolean setScene(byte[] envelope) {
        return setScene(envelope, 0, envelope == null ? 0 : envelope.length);
    }

    public boolean setScene(byte[] data, int offset, int length) {
        if (data == null || length < 19) return false;
        long decodeStart = System.nanoTime();
        int kind = SceneCodec.frameKind(data, offset, length);
        SceneFrame decodedFrame = null;
        ScenePatch decodedPatch = null;
        if (kind == SceneCodec.KIND_FULL) {
            decodedFrame = SceneCodec.decodeFrame(data, offset, length);
            if (decodedFrame != null) {
                for (com.nestvm.host.scene.model.SceneResource resource
                        : decodedFrame.resources.values()) {
                    com.nestvm.host.scene.codec.SceneResourcePayloads.resolve(resource);
                }
            }
        } else if (kind == SceneCodec.KIND_PATCH) {
            decodedPatch = SceneCodec.decodePatch(data, offset, length);
            if (decodedPatch != null) {
                for (com.nestvm.host.scene.model.SceneResource resource
                        : decodedPatch.resources) {
                    com.nestvm.host.scene.codec.SceneResourcePayloads.resolve(resource);
                }
            }
        } else {
            diagnostics.recordProtocolError("unknown scene kind " + kind);
            return false;
        }
        diagnostics.recordDecoded(data, System.nanoTime() - decodeStart);
        if ((kind == SceneCodec.KIND_FULL && decodedFrame == null)
                || (kind == SceneCodec.KIND_PATCH && decodedPatch == null)) {
            diagnostics.recordProtocolError(SceneCodec.lastError());
            android.util.Log.w("NestVmScene", "scene decode rejected kind=" + kind
                    + " error=" + SceneCodec.lastError()
                    + " oldRevision=" + store.revision());
            return false;
        }
        long storeStart = System.nanoTime();
        SceneCommittedEvent event = kind == SceneCodec.KIND_FULL
                ? store.commitFrame(decodedFrame)
                : store.commitPatch(decodedPatch);
        long storeElapsed = System.nanoTime() - storeStart;
        if (event == null && kind == SceneCodec.KIND_PATCH && store.wasStalePatch()) {
            return true;
        }
        if (event == null) {
            diagnostics.recordProtocolError(store.lastError());
            android.util.Log.w("NestVmScene", "scene commit rejected kind=" + kind
                    + " error=" + store.lastError()
                    + " revision=" + store.revision());
            return false;
        }
        diagnostics.recordCommit(event, storeElapsed);
        long updateStart = System.nanoTime();
        Map<Integer, SceneResource> previousResources = event.previous == null
                ? Collections.emptyMap() : event.previous.resources;
        painter.syncResources(previousResources, event.frame.resources);
        geometry.invalidate();
        viewport.onSceneCommitted();
        drawers.onSceneCommitted();
        editor.sync();
        int adapterMutations = diagnostics.adapterLifetimeMutations();
        hostViews.sync();
        surfaces.sync();
        if (!event.renderOrderStable
                || diagnostics.adapterLifetimeMutations() != adapterMutations) {
            painter.rebuild();
        } else {
            diagnostics.recordRenderOrderReuse();
        }
        bringOverlaysToFront();
        if (!event.identityStable) {
            accessibility.refresh();
            anchorAccessibility.refresh();
        }
        boolean first = !hasFirstScene;
        hasFirstScene = true;
        if (event.full) {
            invalidate();
        } else {
            boolean damaged = false;
            for (int[] damage : event.damageRects) {
                if (damage[2] > damage[0] && damage[3] > damage[1]) {
                    painter.invalidateBands(new Rect(
                            damage[0], damage[1], damage[2], damage[3]));
                    damaged = true;
                }
            }
            if (!damaged) invalidate();
        }
        diagnostics.recordUpdate(System.nanoTime() - updateStart);
        sendAccessibilityEvent(first
                ? AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED
                : AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
        if (diagnostics.probeEnabled()) {
            android.util.Log.i("NestVmScene",
                    "scene committed " + diagnostics.snapshot().toString());
        }
        return true;
    }

    public boolean hasScene() {
        return hasFirstScene;
    }

    public SceneFrame sceneFrame() {
        return store.frame();
    }

    /** Active overlay/modal focus scoped layer id, or 0 when unrestricted. */
    public int accessibilityFocusLayerId() {
        SceneLayer scope = overlay.activeOverlayLayer();
        return scope == null ? 0 : overlay.focusLayerId(scope);
    }

    public SceneNode node(int objectId) {
        return store.node(objectId);
    }

    public List<SceneNode> childrenOf(int objectId) {
        return store.children(objectId);
    }

    public List<SceneNode> snapshotNodes() {
        return store.nodes();
    }

    /** Actual bound host view for a Host View or Surface/Media/WebView node. */
    public View hostViewForNode(int objectId) {
        View view = hostViews.viewFor(objectId);
        if (view != null) return view;
        return surfaces.viewFor(objectId);
    }

    public boolean isVisible(SceneNode node) {
        return geometry.isEffectivelyVisible(node);
    }

    public float[] absoluteOrigin(SceneNode node) {
        return geometry.absoluteOrigin(node);
    }

    public SceneResource resource(int id) {
        return store.index().resource(id);
    }

    public SceneNode findByGuestId(int guestViewId) {
        return store.nodeByGuestViewId(guestViewId);
    }

    public View popupAnchor(int guestViewId) {
        SceneNode node = findByGuestId(guestViewId);
        if (node == null) return null;
        if (popupAnchor == null) {
            popupAnchor = new View(getContext());
            popupAnchor.setAlpha(0f);
        }
        hostViews.positionFreeView(popupAnchor, node);
        popupAnchor.bringToFront();
        return popupAnchor;
    }

    public boolean showIme() {
        return editor.showIme();
    }

    public boolean hideIme() {
        return editor.hideIme();
    }

    public void requestAccessibilityVirtualFocus(int virtualId) {
        invalidate();
    }

    @Override
    public AccessibilityNodeProvider getAccessibilityNodeProvider() {
        return accessibility;
    }

    public int accessibilityQueryCount() {
        return accessibility.queryCount() + anchorAccessibility.queryCount();
    }

    public int accessibilityVirtualId(int objectId) {
        return accessibility.virtualIdForObject(objectId);
    }

    public int renderBandCount() {
        return painter.renderBandCount();
    }

    public int surfaceProxyCount() {
        return painter.surfaceProxyCount();
    }

    public boolean renderInterleaved() {
        return painter.renderInterleaved();
    }

    public SceneDiagnostics diagnostics() {
        return diagnostics;
    }

    public String semanticClick(int objectId) {
        return inputRouter.semanticClick(objectId);
    }

    public String semanticLongClick(int objectId) {
        return inputRouter.semanticLongClick(objectId);
    }

    public String semanticFocus(int objectId, boolean focused) {
        return inputRouter.semanticFocus(objectId, focused);
    }

    public String semanticText(int objectId, String text) {
        return inputRouter.semanticText(objectId, text);
    }

    public String semanticSeek(int objectId, int progress, int phase) {
        return inputRouter.semanticSeek(objectId, progress, phase);
    }

    public String semanticRating(int objectId, int milliRating) {
        return inputRouter.semanticRating(objectId, milliRating);
    }

    public boolean isEditorBound(int objectId) {
        return editor.isBound(objectId);
    }

    public void clearScene() {
        store.clear();
        drawers.clear();
        viewport.onSceneCommitted();
        hostViews.releaseAll();
        surfaces.releaseAll();
        editor.release();
        painter.removeAllBands();
        painter.clearCache();
        adapterEnvironment.close();
        if (popupAnchor != null) {
            removeView(popupAnchor);
            popupAnchor = null;
        }
        hasFirstScene = false;
        geometry.invalidate();
        accessibility.refresh();
        anchorAccessibility.refresh();
        invalidate();
    }

    private void handleViewportChanged() {
        geometry.invalidate();
        if (store.frame() == null) {
            invalidate();
            return;
        }
        hostViews.layoutAll();
        surfaces.layoutAll();
        editor.reposition();
        painter.invalidateAll();
    }

    private void bringOverlaysToFront() {
        View popup = popupAnchor != null && popupAnchor.getParent() == this
                ? popupAnchor : null;
        View edit = editor.overlayView();
        // 宿主 ViewGroup 的 bringToFront 会 remove/add 并 requestLayout；
        // 每帧无脑调用会让整棵宿主视图树每帧重新 measure/layout。
        // 只有新增 band 或 overlay 后才需要重排，已就位时直接跳过。
        int count = getChildCount();
        int at = count - 1;
        boolean ordered = true;
        View[] desired = {popup, edit, accessibilityAnchor};
        for (int i = desired.length - 1; i >= 0; i--) {
            View view = desired[i];
            if (view == null) continue;
            if (at < 0 || getChildAt(at) != view) {
                ordered = false;
                break;
            }
            at--;
        }
        if (ordered) return;
        if (popup != null) popup.bringToFront();
        editor.bringToFront();
        accessibilityAnchor.bringToFront();
    }

    @Override
    protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
        super.onSizeChanged(width, height, oldWidth, oldHeight);
        geometry.setViewSize(width, height);
        if (store.frame() != null) {
            geometry.invalidate();
            hostViews.layoutAll();
            surfaces.layoutAll();
            editor.reposition();
            painter.invalidateAll();
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        painter.drawUnderlay(canvas);
    }

    @Override
    protected void dispatchDraw(Canvas canvas) {
        super.dispatchDraw(canvas);
        painter.drawOverlay(canvas);
        if (pressRipple != null) {
            Rect bounds = pressRipple.getBounds();
            if (!bounds.isEmpty()) {
                int save = canvas.save();
                canvas.clipRect(bounds);
                pressRipple.draw(canvas);
                canvas.restoreToCount(save);
            }
        }
    }

    @Override
    public void startPressRipple(SceneNode node, float x, float y) {
        SceneNode target = pressRippleTarget(node, x, y);
        if (target == null) return;
        float[] origin = geometry.absoluteOrigin(target);
        final int left = Math.round(origin[0]);
        final int top = Math.round(origin[1]);
        final int width = target.bounds[2] - target.bounds[0];
        final int height = target.bounds[3] - target.bounds[1];
        if (width <= 0 || height <= 0) return;
        if (pressRipple != null) {
            pressRipple.setCallback(null);
            pressRipple.setVisible(false, false);
        }
        pressRipple = new RippleDrawable(
                ColorStateList.valueOf(PRESS_RIPPLE_COLOR), null,
                new android.graphics.drawable.ColorDrawable(0xFFFFFFFF));
        pressRipple.setCallback(pressRippleCallback);
        pressRipple.setVisible(true, false);
        pressRipple.setBounds(left, top, left + width, top + height);
        pressRipple.setHotspot(x - left, y - top);
        pressRipple.setState(PRESSED_STATE);
        invalidate();
    }

    @Override
    public void endPressRipple() {
        if (pressRipple == null) return;
        pressRipple.setState(ENABLED_STATE);
        invalidate();
    }

    /**
     * List rows are drawn on the Canvas by ExpandableListView; emulate the
     * native ListView selector by drawing a platform RippleDrawable over the
     * pressed item. Only clickable Canvas children of a collection participate.
     */
    private SceneNode pressRippleTarget(SceneNode node, float x, float y) {
        if (node == null || !node.isCanvasPath() || !node.isClickable()
                || (node.flags & SceneSemantics.FLAG_ENABLED) == 0
                || !geometry.isEffectivelyVisible(node)) {
            return null;
        }
        SceneNode collection = null;
        SceneNode current = store.node(node.parentId());
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.semanticRole == SceneSemantics.SCENE_ROLE_COLLECTION
                    || isListSelectorCollection(current)) {
                collection = current;
                break;
            }
            if (current.parentId() == -1) break;
            current = store.node(current.parentId());
        }
        if (collection == null) return null;
        if (!isListSelectorCollection(collection)) return null;
        SceneNode best = null;
        float bestArea = -1f;
        for (SceneNode child : store.children(collection.objectId())) {
            if (child == null || !child.isCanvasPath() || !child.isClickable()
                    || (child.flags & SceneSemantics.FLAG_ENABLED) == 0
                    || !geometry.isEffectivelyVisible(child)) {
                continue;
            }
            float[] origin = geometry.absoluteOrigin(child);
            int width = child.bounds[2] - child.bounds[0];
            int height = child.bounds[3] - child.bounds[1];
            if (width <= 0 || height <= 0) continue;
            if (x < origin[0] || y < origin[1]
                    || x >= origin[0] + width || y >= origin[1] + height) {
                continue;
            }
            float area = (float) width * height;
            if (area > bestArea) {
                bestArea = area;
                best = child;
            }
        }
        return best;
    }

    private static boolean isListSelectorCollection(SceneNode collection) {
        if (collection == null || collection.className == null) return false;
        String name = collection.className;
        int dot = name.lastIndexOf('.');
        String simple = dot >= 0 ? name.substring(dot + 1) : name;
        return simple.endsWith("ListView") || simple.endsWith("GridView");
    }

    @Override
    public boolean onInterceptTouchEvent(MotionEvent event) {
        return inputRouter.onInterceptTouchEvent(event);
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        if (inputRouter.dispatchTouchEvent(event)) return true;
        return super.dispatchTouchEvent(event);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        return inputRouter.onTouchEvent(event);
    }

    @Override
    public boolean onGenericMotionEvent(MotionEvent event) {
        return inputRouter.onGenericMotionEvent(event);
    }

    @Override
    public boolean dispatchKeyEvent(android.view.KeyEvent event) {
        if (inputRouter.dispatchKeyEvent(event)) return true;
        return super.dispatchKeyEvent(event);
    }

    /** 顶层弹层存在时优先按 BACK 关闭弹层；供宿主 Activity/自动化复用。 */
    public boolean dismissTopOverlayByBack() {
        return inputRouter.dismissTopOverlayByBack();
    }

    @Override
    public boolean performClick() {
        super.performClick();
        return true;
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        if (store.frame() == null) return;
        painter.setApkPath(apkPath);
        editor.sync();
        hostViews.sync();
        surfaces.sync();
        painter.rebuild();
        bringOverlaysToFront();
        geometry.invalidate();
        accessibility.refresh();
        anchorAccessibility.refresh();
        invalidate();
    }

    @Override
    protected void onDetachedFromWindow() {
        inputRouter.release();
        drawers.clear();
        viewport.stopFling();
        hostViews.releaseAll();
        surfaces.releaseAll();
        editor.release();
        painter.close();
        adapterEnvironment.close();
        super.onDetachedFromWindow();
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
}
