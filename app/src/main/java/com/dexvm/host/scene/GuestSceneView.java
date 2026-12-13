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
import java.util.Arrays;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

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
    private int bandDiagLogs = 0;  // TEMP DIAG 计数器（定位后移除）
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
        maybeRunHostReadbackProbe();
        probeHandleNodes = 0;
        probeAttached = 0;
        probeMaterialized = 0;
        probeTextFilled = 0;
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
        if (sceneProbeEnabled()) {
            android.util.Log.i("DexVmScene",
                    "scene probe revision=" + decoded.revision
                            + " nodes=" + frame.nodes.size()
                            + " handleNodes=" + probeHandleNodes
                            + " attached=" + probeAttached
                            + " materialized=" + probeMaterialized
                            + " textRead=" + probeTextFilled);
            // 逐节点：宿主视图节点到底带了什么类名/文本，宿主侧实际物化成了什么类型。
            int logged = 0;
            for (SceneDecoder.Node node : frame.nodes) {
                if (node.kind != SceneDecoder.NODE_HOST_VIEW) continue;
                if (logged >= 8) break;
                logged++;
                View hostView = node.hostViewId == 0
                        ? null : HostUiBridge.hostView(node.hostViewId);
                android.util.Log.i("DexVmScene",
                        "host node id=" + node.objectId
                                + " class=" + node.className
                                + " textLen=" + (node.text == null ? -1 : node.text.length())
                                + " hostHandle=" + node.hostViewId
                                + " hostView=" + (hostView == null
                                        ? "null" : hostView.getClass().getSimpleName())
                                + " hostText=" + (hostView instanceof TextView
                                        ? String.valueOf(((TextView) hostView).getText()) : "-"));
            }
            // 聚合统计：正面积 / 可见 / 带文本 / 宿主视图可见性。
            int areaOk = 0;
            int visibleNodes = 0;
            int textNodes = 0;
            int hostNodes = 0;
            int hostVisible = 0;
            for (SceneDecoder.Node node : frame.nodes) {
                int w = node.bounds[2] - node.bounds[0];
                int h = node.bounds[3] - node.bounds[1];
                if (w > 0 && h > 0) areaOk++;
                if ((node.flags & SceneDecoder.FLAG_VISIBLE) != 0) visibleNodes++;
                if (node.text != null && node.text.length() > 0) textNodes++;
                if (node.kind == SceneDecoder.NODE_HOST_VIEW) {
                    hostNodes++;
                    View hostView = node.hostViewId == 0
                            ? null : HostUiBridge.hostView(node.hostViewId);
                    if (hostView != null && hostView.getVisibility() == VISIBLE) hostVisible++;
                }
            }
            // 有面积的文本节点坐标（定位同行叠字：两个节点是否同坐标）。
            // TEMP DIAG（Toolbar 图标缺失归因；定位后移除）：打印 Toolbar 子树。
            {
                java.util.Map<Integer, SceneDecoder.Node> byId = new java.util.HashMap<>();
                for (SceneDecoder.Node n : frame.nodes) byId.put(n.objectId, n);
                int toolbarLogged = 0;
                for (SceneDecoder.Node n : frame.nodes) {
                    SceneDecoder.Node cur = n;
                    boolean inToolbar = false;
                    for (int d = 0; cur != null && d < 16; d++) {
                        if (cur.className != null && cur.className.contains("Toolbar")) {
                            inToolbar = true;
                            break;
                        }
                        if (cur.parentId == 0xFFFFFFFF) break;
                        cur = byId.get(cur.parentId);
                    }
                    if (!inToolbar || toolbarLogged >= 14) continue;
                    toolbarLogged++;
                    android.util.Log.i("DexVmScene",
                            "tb id=" + n.objectId + " cls=" + n.className
                                    + " kind=" + n.kind
                                    + " bounds=" + n.bounds[0] + "," + n.bounds[1] + ","
                                    + n.bounds[2] + "," + n.bounds[3]
                                    + " vis=" + (n.flags & SceneDecoder.FLAG_VISIBLE)
                                    + " img=" + n.imageResourceId
                                    + " bgRes=" + n.backgroundResourceId
                                    + " draw=" + n.drawResourceId
                                    + " navIcon=" + n.navIcon
                                    + " textLen=" + (n.text == null ? -1 : n.text.length()));
                }
            }
            // TEMP DIAG（抽屉行背景/选中态归因；定位后移除）
            {
                java.util.Map<Integer, SceneDecoder.Node> byId = new java.util.HashMap<>();
                for (SceneDecoder.Node n : frame.nodes) byId.put(n.objectId, n);
                int dl = 0;
                for (SceneDecoder.Node n : frame.nodes) {
                    SceneDecoder.Node cur = n;
                    boolean inDrawer = false;
                    for (int d = 0; cur != null && d < 16; d++) {
                        if (cur.className != null && cur.className.contains("DrawerLayout")) { inDrawer = true; break; }
                        if (cur.parentId == 0xFFFFFFFF) break;
                        cur = byId.get(cur.parentId);
                    }
                    if (!inDrawer || n.text == null || n.text.length() == 0 || dl >= 12) continue;
                    dl++;
                    android.util.Log.i("DexVmScene",
                            "drow id=" + n.objectId + " cls=" + n.className
                                    + " text=" + n.text
                                    + " bgColor=" + Integer.toHexString(n.backgroundColor)
                                    + " bgRes=" + n.backgroundResourceId
                                    + " flags=" + n.flags);
                }
            }
            // TEMP DIAG（抽屉 header 子项归因）：header 容器两个子项的几何/可见性。
            if (frame != null) {
                SceneDecoder.Node dr = openDrawerNode();
                if (dr != null) {
                    for (SceneDecoder.Node n : frame.nodes) {
                        if (n.parentId != dr.objectId) continue;
                        for (SceneDecoder.Node kid : childrenOf(n.objectId)) {
                            android.util.Log.i("DexVmScene",
                                    "dhkid parent=" + n.objectId + " id=" + kid.objectId
                                            + " cls=" + kid.className
                                            + " bounds=" + kid.bounds[0] + "," + kid.bounds[1]
                                            + "," + kid.bounds[2] + "," + kid.bounds[3]
                                            + " vis=" + (kid.flags & SceneDecoder.FLAG_VISIBLE)
                                            + " text=" + kid.text);
                        }
                    }
                }
            }
            // TEMP DIAG（抽屉 header 高度归因）：打 header 容器及其子项几何。
            if (frame != null) {
                SceneDecoder.Node dr = openDrawerNode();
                if (dr != null) {
                    for (SceneDecoder.Node n : frame.nodes) {
                        if (n.parentId != dr.objectId) continue;
                        int h = n.bounds[3] - n.bounds[1];
                        android.util.Log.i("DexVmScene",
                                "dhead id=" + n.objectId + " cls=" + n.className
                                        + " bounds=" + n.bounds[0] + "," + n.bounds[1] + ","
                                        + n.bounds[2] + "," + n.bounds[3]
                                        + " h=" + h
                                        + " pad=" + n.padding[0] + "," + n.padding[1] + ","
                                        + n.padding[2] + "," + n.padding[3]
                                        + " kids=" + childrenOf(n.objectId).size());
                    }
                }
            }
            int boxLogged = 0;
            for (SceneDecoder.Node node : frame.nodes) {
                if (boxLogged >= 26) break;
                int tw = node.bounds[2] - node.bounds[0];
                int th = node.bounds[3] - node.bounds[1];
                if (tw <= 0 || th <= 0) continue;
                boxLogged++;
                View hv = node.hostViewId == 0 ? null : HostUiBridge.hostView(node.hostViewId);
                float ax = -1f;
                float ay = -1f;
                if (hv != null) {
                    ax = hv.getX();
                    ay = hv.getY();
                }
                android.util.Log.i("DexVmScene",
                        "box id=" + node.objectId + " parent=" + node.parentId
                                + " cls=" + node.className
                                + " bounds=" + node.bounds[0] + "," + node.bounds[1]
                                + "," + node.bounds[2] + "," + node.bounds[3]
                                + " host=" + (hv == null ? "null" : hv.getClass().getSimpleName())
                                + " xy=" + ax + "," + ay
                                + " hText=" + (hv instanceof TextView
                                        ? String.valueOf(((TextView) hv).getText()) : "-"));
            }
            // 直接子视图全量：宿主物化视图 + 画布带，看是否有游离视图叠在同一处。
            android.util.Log.i("DexVmScene", "children count=" + getChildCount());
            for (int ci = 0; ci < getChildCount(); ci++) {
                View child = getChildAt(ci);
                if (child == null) continue;
                String ct = child instanceof TextView
                        ? String.valueOf(((TextView) child).getText()) : "-";
                android.util.Log.i("DexVmScene",
                        "child[" + ci + "] " + child.getClass().getSimpleName()
                                + " xy=" + child.getX() + "," + child.getY()
                                + " size=" + child.getWidth() + "x" + child.getHeight()
                                + " vis=" + child.getVisibility()
                                + " text=" + ct);
            }
            android.util.Log.i("DexVmScene",
                    "scene stats nodes=" + frame.nodes.size()
                            + " areaOk=" + areaOk
                            + " visible=" + visibleNodes
                            + " text=" + textNodes
                            + " hostNodes=" + hostNodes
                            + " hostVisible=" + hostVisible
                            + " selfVis=" + getVisibility()
                            + " selfSize=" + getWidth() + "x" + getHeight()
                            + " childCount=" + getChildCount());
            // 全量节点几何：确认“没画出来”是边界为零、不可见，还是被裁掉。
            int geomLogged = 0;
            for (SceneDecoder.Node node : frame.nodes) {
                if (geomLogged >= 40) break;
                int gw = node.bounds[2] - node.bounds[0];
                int gh = node.bounds[3] - node.bounds[1];
                // 只看“有宽度但高度塌缩”和“完全为零”的节点，噪声最小。
                if (gw > 0 && gh > 0) continue;
                geomLogged++;
                android.util.Log.i("DexVmScene",
                        "geom id=" + node.objectId
                                + " cls=" + node.className
                                + " kind=" + node.kind
                                + " parent=" + node.parentId
                                + " bounds=" + node.bounds[0] + "," + node.bounds[1]
                                + "," + node.bounds[2] + "," + node.bounds[3]
                                + " vis=" + (node.flags & SceneDecoder.FLAG_VISIBLE)
                                + " textLen=" + (node.text == null ? -1 : node.text.length()));
            }
        }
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
        // 抽屉选中行底色（必须在节点背景循环之后画，否则被抽屉容器的白底盖掉）：
        // guest 侧是 selector 状态图，导出的 bgColor/bgRes 都是 0，宿主拿不到行背景。
        if (frame != null) {
            SceneDecoder.Node openDrawer = openDrawerNode();
            if (openDrawer != null) {
                final int drawerWidth = openDrawer.bounds[2] - openDrawer.bounds[0];
                final float drawerLeft = absoluteOrigin(openDrawer)[0];
                if (drawerWidth > 0) {
                    for (SceneDecoder.Node node : frame.nodes) {
                        if (node.text == null || node.text.length() == 0) continue;
                        if (Color.alpha(node.textColor) == 0) continue;
                        if (node.textColor == 0xFF000000 || node.textColor == 0xFF333333) continue;
                        float[] textOrigin = absoluteOrigin(node);
                        float top = textOrigin[1] - Math.max(node.padding[1], 18);
                        float bottom = textOrigin[1] + (node.bounds[3] - node.bounds[1])
                                + Math.max(node.padding[3], 18);
                        sceneBackgroundPaint.setColor((node.textColor & 0x00FFFFFF) | 0x14000000);
                        canvas.drawRect(drawerLeft, top, drawerLeft + drawerWidth, bottom,
                                sceneBackgroundPaint);
                    }
                }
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
        // Toolbar 导航（汉堡）图标：必须在子视图之后画，否则会被画布带的不透明
        // 背景覆盖（实测放在 onDraw 里完全不显示）。guest 只维护"已设置"状态。
        if (frame != null) {
            for (SceneDecoder.Node node : frame.nodes) {
                if (!node.navIcon) continue;
                final int nw = node.bounds[2] - node.bounds[0];
                final int nh = node.bounds[3] - node.bounds[1];
                if (nw <= 0 || nh <= 0) continue;
                float[] origin = absoluteOrigin(node);
                final float half = Math.min(nw, nh) * 0.105f;
                final float centerX = origin[0] + Math.max(half + 12f, nw * 0.085f);
                final float centerY = origin[1] + nh * 0.5f;
                final float stroke = Math.max(2f, nh * 0.035f);
                sceneBackgroundPaint.setColor(node.textColor != 0 ? node.textColor : 0xFF0E3B33);
                for (int bar = -1; bar <= 1; bar++) {
                    float y = centerY + bar * half * 0.66f;
                    canvas.drawRect(centerX - half, y - stroke / 2f,
                            centerX + half, y + stroke / 2f, sceneBackgroundPaint);
                }
            }
        }
        // Toolbar 溢出菜单（⋮）：guest 只导出"有菜单项"，三个点由宿主画。
        if (frame != null) {
            for (SceneDecoder.Node node : frame.nodes) {
                if (!node.hasMenu) continue;
                final int nw = node.bounds[2] - node.bounds[0];
                final int nh = node.bounds[3] - node.bounds[1];
                if (nw <= 0 || nh <= 0) continue;
                float[] origin = absoluteOrigin(node);
                final float radius = Math.max(2.5f, nh * 0.028f);
                final float cx = origin[0] + nw - radius * 3.4f;
                final float cy = origin[1] + nh * 0.5f;
                sceneBackgroundPaint.setColor(node.textColor != 0 ? node.textColor : 0xFF0E3B33);
                for (int dot = -1; dot <= 1; dot++) {
                    float y = cy + dot * radius * 2.1f;
                    canvas.drawCircle(cx, y, radius, sceneBackgroundPaint);
                }
            }
        }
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

    /** 场景里 DrawerLayout 节点的 objectId（手势开合回灌用）。 */
    private int drawerObjectId() {
        if (frame == null) return 0;
        for (SceneDecoder.Node node : frame.nodes) {
            if (node.className != null && node.className.contains("DrawerLayout")) {
                return node.objectId;
            }
        }
        return 0;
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
        // 抽屉开合：guest 侧 ViewDragHelper 的拖动位移会被反复重置（实测抽屉
        // 只在小范围内抖动、每帧回弹），因此按边缘滑动意图走既有 drawer 回灌
        // 通道下发开合，确保侧滑菜单（含 header）能真正出现。
        if (action == MotionEvent.ACTION_UP) {
            final float dx = event.getX() - downX;
            final float dy = event.getY() - downY;
            final int slop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
            final int threshold = Math.max(slop * 4, 60);
            if (Math.abs(dx) > threshold && Math.abs(dx) > Math.abs(dy)) {
                final int drawerId = drawerObjectId();
                if (drawerId != 0) {
                    NativeBridge.nativeDispatchViewDrawer(drawerId, dx > 0);
                }
            }
        }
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

    /**
     * 该节点是否已由宿主 TextView 自行绘制文本。
     *
     * <p>宿主 TextView 会画自己的文字；画布带若再用 StaticLayout 画同一段文本，
     * 两份字距口径不同就会横向错位叠字（实证："GUEST 线程" 显示成 "GUIEST"）。
     * 只在宿主视图确实是能画文本的类型（TextView 系）时才抑制画布文本。
     */
    boolean hostViewDrawsText(int objectId) {
        // 两条物化路径都要覆盖：hostViewRoots（本地物化表）与 hostViewId（宿主句柄）。
        View root = hostViewRoots.get(objectId);
        if (root == null) {
            SceneDecoder.Node node = node(objectId);
            if (node != null && node.hostViewId != 0) {
                root = HostUiBridge.hostView(node.hostViewId);
            }
        }
        return root instanceof TextView;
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

    // 真实场景统计（marker 文件 host_scene_probe 触发，仅诊断面）：
    // 记录本帧里“带宿主句柄的节点”数量、挂载/物化数量与回读成功数量，
    // 用来确认真机真实场景下 createView 物化与 enrichHostBackedText 都生效。
    private static boolean sSceneProbeChecked;
    private static boolean sSceneProbeEnabled;
    private int probeHandleNodes;
    private int probeAttached;
    private int probeMaterialized;
    private int probeTextFilled;

    // 合成句柄 -> 已物化的宿主 View。Guest 每帧下发的是由 object_id 派生的合成
    // 句柄（scene_protocol 的 0x40000000 段），而 createView 每次返回新的真实
    // 句柄；不按合成句柄缓存就会每帧重建宿主控件（文本每次重推、旧控件泄漏）。
    private final Map<Integer, View> syntheticHostViews = new HashMap<>();

    private boolean sceneProbeEnabled() {
        if (!sSceneProbeChecked) {
            sSceneProbeChecked = true;
            sSceneProbeEnabled = new java.io.File(
                    getContext().getFilesDir(), "host_scene_probe").exists();
        }
        return sSceneProbeEnabled;
    }

    // 设备诊断探针（marker 文件触发）：用真实宿主 TextView 构造一帧合成场景，
    // 跑一次 enrichHostBackedText，确认回读链路真的从宿主对象取到文本与属性。
    private static boolean sHostReadbackProbed;

    private void maybeRunHostReadbackProbe() {
        if (sHostReadbackProbed) return;
        java.io.File marker = new java.io.File(
                getContext().getFilesDir(), "host_readback_probe");
        if (!marker.exists()) return;
        sHostReadbackProbed = true;
        try {
            long handle = HostUiBridge.createView("android.widget.TextView");
            if (handle == 0) {
                android.util.Log.w("DexVmScene", "readback probe: createView returned 0");
                return;
            }
            HostUiBridge.setText(handle, "回读验证-HOST");
            View hostView = HostUiBridge.hostView(handle);
            if (!(hostView instanceof TextView)) {
                android.util.Log.w("DexVmScene", "readback probe: host view not a TextView");
                return;
            }
            SceneDecoder.Frame probe = new SceneDecoder.Frame();
            probe.revision = -1;
            SceneDecoder.Node node = new SceneDecoder.Node();
            node.objectId = 0x7F000001;
            node.hostViewId = (int) handle;
            node.kind = SceneDecoder.NODE_TEXT;
            node.text = "";
            probe.nodes.add(node);
            SceneDecoder.Frame saved = frame;
            frame = probe;
            enrichHostBackedText();
            frame = saved;
            android.util.Log.i("DexVmScene",
                    "readback probe handle=" + handle
                            + " text=" + node.text
                            + " size=" + node.textSize
                            + " color=" + Integer.toHexString(node.textColor)
                            + " gravity=" + node.textGravity
                            + " style=" + node.textStyle);
        } catch (Throwable error) {
            android.util.Log.w("DexVmScene", "readback probe failed", error);
        }
    }

    // 宿主反射类节点不再挂载宿主 View（scene_protocol keep_host_view）：文本状态经反射
    // 从宿主对象读取，交给宿主画布自绘（SceneCanvasRenderer）。
    private void enrichHostBackedText() {
        if (frame == null) return;
        for (SceneDecoder.Node node : frame.nodes) {
            if (node.hostViewId == 0 || node.kind == SceneDecoder.NODE_HOST_VIEW) continue;
            probeHandleNodes++;
            if (!node.text.isEmpty()) continue;
            View view = HostUiBridge.hostView(node.hostViewId);
            if (view == null) continue;
            if (view instanceof TextView) {
                TextView text = (TextView) view;
                CharSequence value = text.getText();
                if (value == null || value.length() == 0) continue;
                node.text = value.toString();
                probeTextFilled++;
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

    // 宿主视图物化：句柄存在但宿主侧没有活 View 时，经 HostUiBridge.createView
    // 建一个并登记新句柄（宿主侧 HOST_VIEWS 表），返回可挂载的 View。
    // 类名按节点种类取：可编辑节点 = EditText，其余宿主节点 = FrameLayout 容器。
    // 宿主可安全物化的控件类：节点类名命中即按真实类建（TextView 才有 setText），
    // 未命中回落容器/输入框，避免把任意 guest 类名交给宿主 Class.forName。
    private static final Set<String> HOST_MATERIALIZABLE = new HashSet<>(Arrays.asList(
            "android.widget.TextView",
            "android.widget.EditText",
            "android.widget.Button",
            "android.widget.Switch",
            "android.widget.ImageView",
            "android.widget.ProgressBar",
            "android.widget.FrameLayout",
            "android.widget.LinearLayout"));

    private static String hostClassFor(SceneDecoder.Node node) {
        // scene_protocol 下发的是简单类名（ClassNameEndsWith 口径，如 "TextView"）；
        // 这里补成 android.widget.* 全限定名再比对白名单。
        String name = node.className;
        if (name != null && name.length() > 0) {
            if (name.indexOf('.') < 0) name = "android.widget." + name;
            if (HOST_MATERIALIZABLE.contains(name)) return name;
        }
        return node.kind == SceneDecoder.NODE_EDITABLE
                ? "android.widget.EditText"
                : "android.widget.FrameLayout";
    }

    private View materializeHostView(SceneDecoder.Node node) {
        final String className = hostClassFor(node);
        // 合成句柄是跨帧稳定的身份；真实句柄只在本帧有效，故按合成句柄登记。
        final int syntheticHandle = node.hostViewId;
        try {
            long handle = HostUiBridge.createView(className);
            if (handle == 0) return null;
            View view = HostUiBridge.hostView(handle);
            if (view != null) {
                if (syntheticHandle != 0) {
                    syntheticHostViews.put(syntheticHandle, view);
                }
                node.hostViewId = (int) handle;
                // guest→宿主方向：lib TextView 只维护文本状态，这里把内容推给
                // 刚物化的宿主 TextView，桥接两侧才一致。
                if (view instanceof TextView && node.text != null
                        && node.text.length() > 0) {
                    ((TextView) view).setText(node.text);
                }
            }
            return view;
        } catch (Throwable error) {
            android.util.Log.w("DexVmScene",
                    "materialize host view failed: " + className, error);
            return null;
        }
    }

    /**
     * 把场景里的文本样式应用到宿主 TextView。
     *
     * <p>此前只在物化/同步时推文本，从不推 textSize/textColor，宿主 TextView
     * 全按默认 15sp + 默认色渲染：与直装对比表现为「字更小、全部发灰」。
     * textSize 是 guest 侧像素值，按 PX 单位写入才对得上。
     */
    private void applyTextViewStyle(View view, SceneDecoder.Node node) {
        if (!(view instanceof TextView)) return;
        TextView text = (TextView) view;
        if (node.textSize > 0f) {
            float currentSize = text.getTextSize();
            if (Math.abs(currentSize - node.textSize) > 0.5f) {
                text.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, node.textSize);
            }
        }
        if (node.textColor != 0 && text.getCurrentTextColor() != node.textColor) {
            text.setTextColor(node.textColor);
        }
        // 内距：场景帧此前完全不携带 padding，宿主控件只能贴在节点左上角，
        // 实测抽屉菜单项文字内距直装 64px、桥接 0px。这里按场景值设置。
        if (node.padding[0] != text.getPaddingLeft()
                || node.padding[1] != text.getPaddingTop()
                || node.padding[2] != text.getPaddingRight()
                || node.padding[3] != text.getPaddingBottom()) {
            text.setPadding(node.padding[0], node.padding[1],
                    node.padding[2], node.padding[3]);
        }
    }

    /** guest -> 宿主：只在本帧文本与宿主当前文本不一致时推一次。 */
    private void syncHostViewText(View view, SceneDecoder.Node node) {
        applyTextViewStyle(view, node);
        if (!(view instanceof TextView) || node.text == null || node.text.length() == 0) {
            return;
        }
        TextView text = (TextView) view;
        CharSequence current = text.getText();
        if (current != null && node.text.contentEquals(current)) return;
        text.setText(node.text);
    }

    private void syncHostViews() {
        if (frame == null) return;
        SceneDecoder.Node drawer = openDrawerNode();
        Map<Integer, SceneDecoder.Node> wanted = new HashMap<>();
        Map<Integer, View> wantedViews = new HashMap<>();
        Set<Integer> liveSyntheticHandles = new HashSet<>();
        for (SceneDecoder.Node node : frame.nodes) {
            if (node.kind == SceneDecoder.NODE_HOST_VIEW && node.hostViewId != 0) {
                wanted.put(node.objectId, node);
                final int issuedHandle = node.hostViewId;
                liveSyntheticHandles.add(issuedHandle);
                View view = HostUiBridge.hostView(issuedHandle);
                if (view == null) view = syntheticHostViews.get(issuedHandle);
                if (view == null) {
                    view = materializeHostView(node);
                    if (view != null) probeMaterialized++;
                } else {
                    probeAttached++;
                    // 复用已有宿主控件时保持 guest 文本与宿主一致（先前只在物化
                    // 那一次推文本，后续帧的 setText 不会到宿主）。
                    syncHostViewText(view, node);
                }
                if (view != null) wantedViews.put(node.objectId, view);
            }
        }
        if (!syntheticHostViews.isEmpty()) {
            syntheticHostViews.keySet().retainAll(liveSyntheticHandles);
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
        // 白色面板与 header 底不再用子视图合成：onDraw 已按抽屉/hheader 边界画，
        // 而子视图会盖住 onDraw 里画的「选中项行背景」（实测选中行浅绿底丢失）。
        if (drawerPanel != null) drawerPanel.setVisibility(GONE);
        if (drawerHeaderPanel != null) drawerHeaderPanel.setVisibility(GONE);
        SceneDecoder.Node header = drawerHeaderNode(drawer);
        // 白色面板只铺 header 以下：先前整块铺满抽屉会把 header 副标题的下半截
        // 盖掉（实证 "DEX VM UI showcase" 只剩上半截字形）。
        {
            float[] drawerOrigin = absoluteOrigin(drawer);
            final int drawerWidth = Math.max(1, drawer.bounds[2] - drawer.bounds[0]);
            final int drawerHeight = Math.max(1, drawer.bounds[3] - drawer.bounds[1]);
            int topOffset = 0;
            if (header != null) {
                topOffset = Math.max(0, header.bounds[3] - drawer.bounds[1]);
            }
            FrameLayout.LayoutParams panelParams = new FrameLayout.LayoutParams(
                    drawerWidth, Math.max(1, drawerHeight - topOffset));
            drawerPanel.setLayoutParams(panelParams);
            drawerPanel.setX(drawerOrigin[0]);
            drawerPanel.setY(drawerOrigin[1] + topOffset);
        }
        drawerPanel.bringToFront();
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
            if (proxy == null && node.hostViewId != 0
                    && HostUiBridge.hostView(node.hostViewId) != null) {
                // 该节点已物化成宿主视图（hostViewId 路径），由宿主视图自己绘制；
                // 若仍进画布带就会与宿主视图重复绘制，横向度量差异造成叠字
                // （"GUEST 线程" 显示成 "GUIEST 线程"）。
                continue;
            }
            items.add(new RenderItem(node.objectId, proxy, effectiveZ(node), index));
        }
        items.sort((left, right) -> {
            int byZ = Long.compare(left.z, right.z);
            return byZ != 0 ? byZ : Integer.compare(left.order, right.order);
        });

        List<Object> sequence = new ArrayList<>();
        List<Integer> current = new ArrayList<>();
        for (RenderItem item : items) {
            if (item.proxy == null) {
                current.add(item.nodeId);
                continue;
            }
            // 已物化成宿主视图的节点交给宿主视图绘制：此前的顺序是“先把节点
            // 加进画布带、再发出代理”，同一文本会被画两遍（TextView 一次 +
            // 画布一次），横向度量差异造成字形错位叠字（"GUEST 线程" 显示成
            // "GUIEST 线程"）。
            if (!current.isEmpty()) {
                sequence.add(new ArrayList<>(current));
                current.clear();
            }
            sequence.add(item.proxy);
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
                {
                    SceneCanvasBand target = renderBands.get(bandIndex++);
                    target.setNodes(nodes);
                    // TEMP DIAG：画布带实际承担的节点（判断是否重复绘制宿主文本）。
                    if (bandDiagLogs < 3) {
                        StringBuilder sb = new StringBuilder();
                        for (Integer nid : nodes) {
                            SceneDecoder.Node bn = node(nid);
                            if (bn == null) continue;
                            if (bn.text != null && bn.text.length() > 0) {
                                sb.append(nid).append(':').append(bn.text).append('|');
                            }
                        }
                        bandDiagLogs++;
                        android.util.Log.i("DexVmScene",
                                "band nodes=" + nodes.size() + " texts=" + sb);
                    }
                }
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
        // 文本节点高度兜底：guest 侧量出的高度可能小于宿主实际行高（实证
        // 抽屉 header 副标题 42px 字号只分到 47px 高，"DEX VM UI showcase"
        // 被自身边界切掉下半截）。按宿主字体度量补足，避免裁字。
        if (view instanceof TextView && node.text != null && node.text.length() > 0
                && node.textSize > 0f) {
            // 用场景里的 textSize 估算行高：物化时宿主的画笔/字号可能还没同步，
            // 读 Paint 度量会得到偏小值而不生效（实证 header 副标题仍被切）。
            int needed = (int) Math.ceil(node.textSize * 1.3f) + 2;
            if (needed > height) height = needed;
        }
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
