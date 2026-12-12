package com.dexvm.host.scene;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Matrix;
import android.os.SystemClock;
import android.util.AttributeSet;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewConfiguration;
import android.view.accessibility.AccessibilityNodeProvider;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.FrameLayout;
import android.widget.TextView;

import com.dexvm.host.NativeBridge;
import com.dexvm.host.platform.HostUiBridge;

import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Generic renderer for Guest-owned View semantics. Ordinary Guest nodes are
 * painted here; this class never creates widgets based on Guest class names.
 */
public final class GuestSceneView extends FrameLayout {
    private final SceneCanvasRenderer renderer = new SceneCanvasRenderer(this);
    private final android.graphics.Paint sceneBackgroundPaint =
            new android.graphics.Paint();
    private final android.graphics.Paint drawerScrimPaint =
            new android.graphics.Paint();
    private View drawerPanel;
    private View drawerHeaderPanel;
    private final Map<Integer, SceneDecoder.Node> nodesById = new HashMap<>();
    private final Map<Integer, List<SceneDecoder.Node>> children = new HashMap<>();
    private final Map<Integer, GuestSurfaceHostView> surfaceViews = new HashMap<>();
    private final Map<Integer, View> hostViewAttachments = new HashMap<>();
    private final Map<Integer, View> hostViewRoots = new HashMap<>();
    private final Map<View, Runnable> pendingPositions = new HashMap<>();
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
    private int pressedLongObjectId;
    private int pressedHostClickObjectId;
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
        drawerScrimPaint.setColor(0x73000000);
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
        this.apkPath = apkPath;
        renderer.setApkPath(apkPath);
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
            android.util.Log.w("DexVmScene",
                    "scene decode rejected kind=" + kind
                            + " frameRevision=" + (frame == null ? -1 : frame.revision)
                            + " decoded=" + (decoded == null ? "null" : decoded.revision)
                            + " layers=" + (decoded == null ? -1 : decoded.layers.size())
                            + " nodes=" + (decoded == null ? -1 : decoded.nodes.size()));
            return false;
        }
        Map<Integer, SceneDecoder.Resource> previousResources = frame == null
                ? Collections.emptyMap() : frame.resources;
        frame = decoded;
        enrichHostBackedText();
        renderer.syncResources(previousResources, decoded.resources);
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
        syncHostViews();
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

    boolean shouldDrawNode(SceneDecoder.Node node) {
        SceneDecoder.Node drawer = openDrawerNode();
        if (drawer == null || node == null) return true;
        SceneDecoder.Node current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.objectId == drawer.objectId) return true;
            if (current.parentId == 0xFFFFFFFF) break;
            current = node(current.parentId);
        }
        return false;
    }

    public void clearScene() {
        frame = null;
        nodesById.clear();
        children.clear();
        orderedNodes.clear();
        for (View view : hostViewRoots.values()) removeView(view);
        hostViewAttachments.clear();
        hostViewRoots.clear();
        for (Map.Entry<View, Runnable> entry : pendingPositions.entrySet()) {
            entry.getKey().removeCallbacks(entry.getValue());
        }
        pendingPositions.clear();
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
        SceneDecoder.Node drawer = openDrawerNode();
        if (drawer != null) {
            float[] origin = absoluteOrigin(drawer);
            sceneBackgroundPaint.setColor(Color.WHITE);
            canvas.drawRect(origin[0], origin[1],
                    origin[0] + drawer.bounds[2] - drawer.bounds[0],
                    origin[1] + drawer.bounds[3] - drawer.bounds[1],
                    sceneBackgroundPaint);
            SceneDecoder.Node header = drawerHeaderNode(drawer);
            if (header != null) {
                float[] headerOrigin = absoluteOrigin(header);
                sceneBackgroundPaint.setColor(0xFF0E3B33);
                canvas.drawRect(headerOrigin[0], headerOrigin[1],
                        headerOrigin[0] + header.bounds[2] - header.bounds[0],
                        headerOrigin[1] + header.bounds[3] - header.bounds[1],
                        sceneBackgroundPaint);
            }
        }
        for (SceneDecoder.Node node : frame.nodes) {
            if (node.backgroundResourceId != 0
                    || Color.alpha(node.backgroundColor) != 0) {
                renderer.drawNodeBackground(canvas, node);
            }
        }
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
        int drawerWidth = openDrawerWidth();
        if (drawerWidth > 0 && drawerWidth < getWidth()) {
            canvas.drawRect(drawerWidth, 0, getWidth(), getHeight(),
                    drawerScrimPaint);
        }
        if (transientOverscrollAt == 0) return;
        long elapsed = SystemClock.uptimeMillis() - transientOverscrollAt;
        if (elapsed >= 220) {
            transientOverscrollAt = 0;
            return;
        }
        renderer.drawOverscrollGlow(canvas, getWidth(), getHeight(),
                transientOverscrollX, transientOverscrollY,
                1f - elapsed / 220f);
        postInvalidateOnAnimation();
    }

    private int openDrawerWidth() {
        SceneDecoder.Node drawer = openDrawerNode();
        return drawer == null ? 0 : drawer.bounds[2] - drawer.bounds[0];
    }

    private SceneDecoder.Node openDrawerNode() {
        if (frame == null) return null;
        int viewportWidth = Math.max(1, frame.viewportWidth);
        int viewportHeight = Math.max(1, frame.viewportHeight);
        for (SceneDecoder.Layer layer : frame.layers) {
            for (SceneDecoder.Node node : frame.nodes) {
                if (node.parentId != layer.rootId || !isVisible(node)) continue;
                int width = node.bounds[2] - node.bounds[0];
                int height = node.bounds[3] - node.bounds[1];
                if (node.bounds[0] == 0 && width >= 120
                        && width < viewportWidth
                        && height >= viewportHeight * 9 / 10) {
                    return node;
                }
            }
        }
        return null;
    }

    private SceneDecoder.Node drawerHeaderNode(SceneDecoder.Node drawer) {
        if (frame == null) return null;
        int limit = frame.viewportHeight / 3;
        for (SceneDecoder.Node node : frame.nodes) {
            if (node.parentId != drawer.objectId || !isVisible(node)) continue;
            int height = node.bounds[3] - node.bounds[1];
            if (node.bounds[1] == 0 && height > 0 && height < limit) {
                return node;
            }
        }
        return null;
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

    float effectiveAlpha(SceneDecoder.Node node) {
        float alpha = 1f;
        SceneDecoder.Node current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if ((current.flags & SceneDecoder.FLAG_VISIBLE) == 0) return 0f;
            alpha *= Math.max(0f, Math.min(1f, current.alpha));
            if (current.parentId == 0xFFFFFFFF) break;
            current = this.node(current.parentId);
        }
        return alpha;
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

    SceneDecoder.Resource resource(int id) {
        return frame == null ? null : frame.resources.get(id);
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
            pressedHostClickObjectId = 0;
            for (int i = frame.layers.size() - 1; i >= 0; i--) {
                SceneDecoder.Node root = node(frame.layers.get(i).rootId);
                SceneDecoder.Node hit = root == null ? null
                        : hitNode(root, new Matrix(), event.getX(), event.getY());
                if (hit != null) {
                    if (hit.kind == SceneDecoder.NODE_HOST_VIEW
                            && (hit.flags & SceneDecoder.FLAG_CLICKABLE) != 0) {
                        pressedHostClickObjectId = hit.objectId;
                    }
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
        if (action == MotionEvent.ACTION_UP && !longPressFired
                && pressedHostClickObjectId != 0) {
            int slop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
            float dx = event.getX() - downX;
            float dy = event.getY() - downY;
            if (dx * dx + dy * dy <= slop * slop) {
                // Host-backed nodes use the semantic click回灌 path. Their
                // reflected dispatchTouchEvent does not reliably reach the Guest
                // listener, while objectId click is stable and synchronous.
                NativeBridge.nativeDispatchViewObjectClick(pressedHostClickObjectId);
            }
        }
        if (action == MotionEvent.ACTION_UP
                || action == MotionEvent.ACTION_CANCEL) {
            pressedHostClickObjectId = 0;
        }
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

    boolean isEditorBound(int objectId) {
        return editor != null && editor.boundObjectId() == objectId;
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
        syncDrawerPanels(openDrawerNode(), hostViewAttachments);
        if (popupAnchor != null) popupAnchor.bringToFront();
        if (editor != null && editor.getVisibility() == VISIBLE) editor.bringToFront();
        accessibilityAnchor.bringToFront();
    }

    // 宿主反射类节点不再挂载宿主 View（scene_protocol keep_host_view）：文本状态经反射
    // 从宿主对象读取，交给宿主画布自绘（SceneCanvasRenderer）。
    private void enrichHostBackedText() {
        if (frame == null) return;
        for (SceneDecoder.Node node : frame.nodes) {
            if (node.hostViewId == 0 || node.kind == SceneDecoder.NODE_HOST_VIEW) continue;
            if (!node.text.isEmpty()) continue;
            View view = HostUiBridge.hostView(node.hostViewId);
            if (view == null) continue;
            if (view instanceof TextView) {
                TextView text = (TextView) view;
                CharSequence value = text.getText();
                if (value == null || value.length() == 0) continue;
                node.text = value.toString();
                node.textSize = text.getTextSize();
                node.textColor = text.getCurrentTextColor();
                node.textGravity = text.getGravity();
                node.textStyle = text.getTypeface() != null ? text.getTypeface().getStyle() : 0;
            } else if (view instanceof android.widget.Toolbar) {
                CharSequence title = ((android.widget.Toolbar) view).getTitle();
                if (title == null || title.length() == 0) continue;
                node.text = title.toString();
                TextView titleView = firstTextViewChild(view);
                if (titleView != null) {
                    node.textSize = titleView.getTextSize();
                    node.textColor = titleView.getCurrentTextColor();
                    node.textGravity = titleView.getGravity();
                }
            }
        }
    }

    private TextView firstTextViewChild(View view) {
        if (!(view instanceof ViewGroup)) return null;
        ViewGroup group = (ViewGroup) view;
        for (int index = 0; index < group.getChildCount(); index++) {
            View child = group.getChildAt(index);
            if (child instanceof TextView) return (TextView) child;
        }
        return null;
    }

    private void syncHostViews() {
        if (frame == null) return;
        SceneDecoder.Node drawer = openDrawerNode();
        Map<Integer, SceneDecoder.Node> wanted = new HashMap<>();
        Map<Integer, View> wantedViews = new HashMap<>();
        for (SceneDecoder.Node node : frame.nodes) {
            if (node.kind == SceneDecoder.NODE_HOST_VIEW && node.hostViewId != 0) {
                wanted.put(node.objectId, node);
                View view = HostUiBridge.hostView(node.hostViewId);
                if (view != null) wantedViews.put(node.objectId, view);
            }
        }
        for (Integer id : new ArrayList<>(hostViewAttachments.keySet())) {
            if (wanted.containsKey(id)) continue;
            View view = hostViewAttachments.remove(id);
            hostViewRoots.remove(id);
            if (view != null && view.getParent() == this) removeView(view);
        }
        hostViewRoots.clear();
        for (SceneDecoder.Node node : frame.nodes) {
            if (!wanted.containsKey(node.objectId)) continue;
            View view = wantedViews.get(node.objectId);
            if (view == null) continue;
            View previous = hostViewAttachments.put(node.objectId, view);
            if (previous != view && previous != null && previous.getParent() == this) {
                removeView(previous);
            }
            View hostAncestor = nearestMountedHostAncestor(view, wantedViews);
            if (hostAncestor == null) {
                if (view.getParent() instanceof ViewGroup
                        && view.getParent() != this) {
                    ((ViewGroup) view.getParent()).removeView(view);
                }
                if (view.getParent() != this) addView(view);
                hostViewRoots.put(node.objectId, view);
                positionProxy(view, node);
            }
            boolean visible = effectivelyVisible(node);
            if (visible && drawer != null) {
                SceneDecoder.Node current = node;
                boolean insideDrawer = false;
                for (int depth = 0; current != null && depth < 128; depth++) {
                    if (current.objectId == drawer.objectId) {
                        insideDrawer = true;
                        break;
                    }
                    if (current.parentId == 0xFFFFFFFF) break;
                    current = node(current.parentId);
                }
                visible = insideDrawer;
            }
            view.setVisibility(visible ? VISIBLE : INVISIBLE);
            view.setAlpha(node.alpha);
            if (view instanceof TextView && node.textStyle != 0) {
                android.graphics.Typeface base =
                        (node.textStyle & android.graphics.Typeface.BOLD) != 0
                                ? android.graphics.Typeface.DEFAULT_BOLD
                                : android.graphics.Typeface.DEFAULT;
                ((TextView) view).setTypeface(base, node.textStyle);
            }
        }
        syncDrawerPanels(drawer, wantedViews);
    }

    private void syncDrawerPanels(SceneDecoder.Node drawer,
                                  Map<Integer, View> wantedViews) {
        if (drawer == null) {
            if (drawerPanel != null) drawerPanel.setVisibility(GONE);
            if (drawerHeaderPanel != null) drawerHeaderPanel.setVisibility(GONE);
            return;
        }
        if (drawerPanel == null) {
            drawerPanel = new View(getContext());
            drawerPanel.setBackgroundColor(Color.WHITE);
            addView(drawerPanel);
        }
        if (drawerHeaderPanel == null) {
            drawerHeaderPanel = new View(getContext());
            drawerHeaderPanel.setBackgroundColor(0xFF0E3B33);
            addView(drawerHeaderPanel);
        }
        drawerPanel.setVisibility(VISIBLE);
        positionProxy(drawerPanel, drawer);
        drawerPanel.bringToFront();

        SceneDecoder.Node header = drawerHeaderNode(drawer);
        if (header == null) {
            drawerHeaderPanel.setVisibility(GONE);
        } else {
            drawerHeaderPanel.setVisibility(VISIBLE);
            positionProxy(drawerHeaderPanel, header);
            drawerHeaderPanel.bringToFront();
        }

        // Menu labels are host proxies; re-stack only drawer descendants above
        // the opaque panel while leaving the scrim above everything.
        for (SceneDecoder.Node node : frame.nodes) {
            if (node.parentId == 0xFFFFFFFF || node.objectId == drawer.objectId) {
                continue;
            }
            View view = wantedViews.get(node.objectId);
            if (view == null) continue;
            SceneDecoder.Node current = node;
            boolean insideDrawer = false;
            for (int depth = 0; current != null && depth < 128; depth++) {
                if (current.objectId == drawer.objectId) {
                    insideDrawer = true;
                    break;
                }
                if (current.parentId == 0xFFFFFFFF) break;
                current = node(current.parentId);
            }
            if (insideDrawer && effectivelyVisible(node)) view.bringToFront();
        }
    }

    private View nearestMountedHostAncestor(
            View view, Map<Integer, View> wantedViews) {
        android.view.ViewParent parent = view.getParent();
        while (parent instanceof View) {
            for (View candidate : wantedViews.values()) {
                if (candidate == parent && isMountedInScene((View) parent)) {
                    return (View) parent;
                }
            }
            parent = ((View) parent).getParent();
        }
        return null;
    }

    private boolean isMountedInScene(View view) {
        android.view.ViewParent parent = view.getParent();
        while (parent instanceof View) {
            if (parent == this) return true;
            parent = ((View) parent).getParent();
        }
        return false;
    }

    private boolean effectivelyVisible(SceneDecoder.Node node) {
        SceneDecoder.Node current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if ((current.flags & SceneDecoder.FLAG_VISIBLE) == 0
                    || current.alpha <= 0f) {
                return false;
            }
            if (current.parentId == 0xFFFFFFFF) break;
            current = node(current.parentId);
        }
        return true;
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
            View hostView = hostViewRoots.get(node.objectId);
            View proxy = hostView != null
                    ? hostView
                    : proxyNodes.containsKey(node.objectId) && proxyVisible(node)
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
            SceneCanvasBand band = new SceneCanvasBand(getContext(), this, renderer);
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
        if (node.parentId == 0xFFFFFFFF && width <= 1 && height <= 1 && frame != null) {
            width = Math.max(1, frame.viewportWidth);
            height = Math.max(1, frame.viewportHeight);
        }
        float[] origin = absoluteOrigin(node);
        FrameLayout.LayoutParams params = new FrameLayout.LayoutParams(width, height);
        params.leftMargin = 0;
        params.topMargin = 0;
        view.setLayoutParams(params);
        final float originX = origin[0];
        final float originY = origin[1];
        Runnable previous = pendingPositions.get(view);
        if (previous != null) view.removeCallbacks(previous);
        Runnable position = () -> {
            view.setX(originX);
            view.setY(originY);
            pendingPositions.remove(view);
        };
        pendingPositions.put(view, position);
        view.postOnAnimation(position);
        view.setPivotX(0f);
        view.setPivotY(0f);
        view.setScaleX((float) Math.hypot(node.matrix[0], node.matrix[3]));
        view.setScaleY((float) Math.hypot(node.matrix[1], node.matrix[4]));
        view.setRotation((float) Math.toDegrees(Math.atan2(node.matrix[3], node.matrix[0])));
    }

    public float[] absoluteOrigin(SceneDecoder.Node node) {
        float x = 0f;
        float y = 0f;
        Map<Integer, SceneDecoder.Node> currentNodes = new HashMap<>();
        if (frame != null) {
            for (SceneDecoder.Node candidate : frame.nodes) {
                currentNodes.put(candidate.objectId, candidate);
            }
        }
        SceneDecoder.Node current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            x += current.bounds[0];
            y += current.bounds[1];
            if (current.parentId == 0xFFFFFFFF) break;
            current = currentNodes.get(current.parentId);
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
        renderer.close();
    }
}
