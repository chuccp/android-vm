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
    /**
     * 每个宿主控件上一帧已应用过的 Node 实例。
     *
     * <p>增量帧里未变化的节点是同一个 Node 实例（applyPatch 直接复用基线
     * 对象），此时文本/样式/控件状态必然与上一帧一致，可以整段跳过。此前
     * 每帧对 163 个控件无条件重推，打开抽屉那一帧因此要 40-60ms。
     */
    private final Map<Integer, SceneDecoder.Node> appliedNodeInstances = new HashMap<>();
    private final Map<Integer, View> hostViewRoots = new HashMap<>();
    private final Map<View, Runnable> pendingPositions = new HashMap<>();
    private final List<SceneCanvasBand> renderBands = new ArrayList<>();
    /** 上一帧实际下发过的子视图顺序（用于跳过无变化的 bringToFront 重排）。 */
    private final List<View> lastOrderedChildren = new ArrayList<>();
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
    /** 按下点落在汉堡导航热区内的节点（0 = 无）。 */
    private int pressedNavObjectId;
    /** 最近一次下发「关闭抽屉」的时间（用于关闭动画期间恢复内容可见）。 */
    private long drawerClosedAtMs;


    /**
     * 抽屉滑入的逐帧驱动。
     *
     * <p>关键点：动画期间必须自己重排抽屉内的宿主控件。菜单文字是宿主
     * TextView 代理，位置只在 syncHostViews 里算一次——如果只推进画布进度，
     * 文字会停在旧坐标（实测动画结束后菜单文字整体消失）。这里每帧同时
     * 推进进度、重排抽屉子树、重绘画布与面板。
     */
    /** 内容 ScrollView 的纵向滚动偏移（场景帧不携带滚动量，由宿主维护）。 */
    private int sceneScrollY;
    /**
     * 本次手势已被宿主的内容滚动接管（对应直装的嵌套滚动：外层 ScrollView
     * 能滚时内层 RecyclerView 不动）。接管后不再向 guest 下发原始触摸。
     */
    private boolean scrollGestureConsumed;
    /** 上一次 MOVE 的 y（逐帧增量滚动用）。 */
    private float lastMoveY;
    /** 松手惯性（px/s）；0 表示没有正在进行的 fling。 */
    private float flingVelocity;
    private android.view.VelocityTracker velocityTracker;

    /** 逐帧衰减的惯性滚动：与直装的 fling 手感对齐。 */
    private final Runnable flingStep = new Runnable() {
        @Override
        public void run() {
            if (Math.abs(flingVelocity) < 40f) {
                flingVelocity = 0f;
                return;
            }
            final int maxScroll = scrollContainerMax();
            if (maxScroll <= 0) {
                flingVelocity = 0f;
                return;
            }
            int delta = (int) (flingVelocity * 0.016f);
            int next = Math.max(0, Math.min(maxScroll, sceneScrollY - delta));
            if (next == sceneScrollY) {
                flingVelocity = 0f;
                return;
            }
            int scrollDelta = next - sceneScrollY;
            sceneScrollY = next;
            flingVelocity *= 0.92f;
            shiftScrollBoundHostViews(scrollDelta);
            invalidateBands(new android.graphics.Rect(0, 0, getWidth(), getHeight()));
            postOnAnimation(this);
        }
    };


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
        // 直装（AndroidX DrawerLayout）默认 scrim 是 0x99000000；此前用
        // 0x73000000 偏淡一档。实测遮挡层稳定后：直装该区域亮度 99/252，
        // 桥接 140/253 —— 反推 alpha 0.607 vs 0.447，正是 0x99 与 0x73。
        drawerScrimPaint.setColor(0x99000000);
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
        cachedDrawerFrame = null;
        cachedScrollFrame = null;
        cachedOverlayFrame = null;
        cachedOverlayComputed = false;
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
        clampSceneScroll();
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

    /**
     * 节点是否需要画。
     *
     * <p>此前抽屉打开时把「不在抽屉里」的节点整片判为不画，于是拉开抽屉后
     * 右侧内容直接消失（直装里内容在遮罩下依然可见）。现在一律参与绘制，
     * 被抽屉盖住的部分由画布带按抽屉右边缘裁剪。
     */
    boolean shouldDrawNode(SceneDecoder.Node node) {
        return node != null;
    }

    /**
     * 抽屉右边缘的当前像素位置；0 = 无抽屉。
     *
     * <p>必须取面板自身的右边界（{@code bounds[2]}），不能取"面板宽度"：
     * 滑入过程中面板左边是负的，右边界随动画从 0 推进到 600，遮罩与内容裁剪
     * 都要跟着这条边走 —— 直装里遮挡层就是随着抽屉一起淡入推进的。
     */
    int drawerEdgePx() {
        SceneDecoder.Node drawer = openDrawerNode();
        if (drawer == null) return 0;
        return Math.max(0, drawer.bounds[2]);
    }

    /** 节点是否属于抽屉子树（含抽屉自身）。 */
    boolean isInsideDrawer(SceneDecoder.Node target) {
        SceneDecoder.Node drawer = openDrawerNode();
        if (drawer == null || target == null) return false;
        SceneDecoder.Node current = target;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.objectId == drawer.objectId) return true;
            if (current.parentId == 0xFFFFFFFF) break;
            current = node(current.parentId);
        }
        return false;
    }

    public void clearScene() {
        frame = null;
        cachedDrawerFrame = null;
        cachedDrawerNode = null;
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
        // 叠加层卡片底板画在 onDraw（画布带是子视图，叠加内容会盖在底板上）；
        // Dialog 的遮罩在 dispatchDraw 里绕开这块矩形铺，浮层则只靠挖洞。
        SceneDecoder.Layer overlay = activeDialogLayer();
        if (overlay != null) {
            float[] card = dialogCardRect(node(overlay.rootId));
            if (card != null) {
                sceneBackgroundPaint.setStyle(android.graphics.Paint.Style.FILL);
                sceneBackgroundPaint.setColor(Color.WHITE);
                canvas.drawRoundRect(card[0], card[1], card[2], card[3], 28f, 28f,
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

        // Toolbar 导航（汉堡）图标：必须在子视图之后画，否则会被画布带的不透明
        // 背景覆盖（实测放在 onDraw 里完全不显示）。guest 只维护"已设置"状态。
        if (frame != null) {
            for (SceneDecoder.Node node : frame.nodes) {
                if (!node.navIcon) continue;
                final int nw = node.bounds[2] - node.bounds[0];
                final int nh = node.bounds[3] - node.bounds[1];
                if (nw <= 0 || nh <= 0) continue;
                float[] origin = absoluteOrigin(node);
                // AOSP MaterialToolbar 口径：栏高 56dp、导航图标 24dp、起始内距 16dp。
                // 此前按栏高的 10.5%/8.5% 手调比例，图标墨迹只有 36x25px、左缘落在 74px；
                // 直装同一 APK 实测墨迹 53x34px、左缘 58px（= 16dp 内距 + 24dp 盒内居中）。
                // 这里改按 AOSP 比例还原：图标盒 = 栏高 * 24/56，盒子起点 = 栏高 * 16/56，
                // 墨迹取 ic_menu 在 24dp 盒内的实际占比（宽 73.6%、高 47.2%、线宽 5.6%、
                // 三横线中心距 20.8%），逐项与直装对齐。
                final float iconBox = nh * (24f / 56f);
                final float inset = nh * (16f / 56f);
                // 墨迹占比按直装逐像素反推（图标盒 72px 时：横线宽 54、粗 6、行距 18、
                // 盒内居中 -> 左缘 57/右缘 110、上缘 63/下缘 104）。
                final float half = iconBox * 0.375f;
                final float barGap = iconBox * 0.25f;
                final float centerX = origin[0] + inset + iconBox * 0.5f;
                final float centerY = origin[1] + nh * 0.5f;
                final float stroke = Math.max(2f, iconBox * 0.0834f);
                sceneBackgroundPaint.setColor(node.textColor != 0 ? node.textColor : 0xFF0E3B33);
                for (int bar = -1; bar <= 1; bar++) {
                    float y = centerY + bar * barGap;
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
                // 与直装逐像素对齐（栏高 168px 时实测）：点直径 12、行距 18、中心距
                // 右边缘 66.5px，三个点整体在栏内垂直居中。此前按 radius*3.4 定位、
                // 直径只有 9.4、行距 9.9，且整体比直装右移约 50px。
                final float radius = Math.max(2.5f, nh * (6f / 168f));
                final float gap = nh * (18f / 168f);
                final float cx = origin[0] + nw - nh * (66.5f / 168f);
                final float cy = origin[1] + nh * 0.5f;
                // 颜色与导航图标不同源：直装实测溢出图标是 ?attr/colorControlNormal 的
                // 灰 #666666，而汉堡用的是墨绿 #0E3731。此前两者共用 textColor 兜底色，
                // 三个点被画成墨绿。场景帧不携带图标 tint，这里取同一 APK 直装的实测值。
                // 着色由场景帧携带（kPropIconTint ← guest Toolbar.mOverflowIconTint）；
                // 帧里没带（旧帧或非 Toolbar 节点）时才回落 Material 浅色主题的等价值。
                sceneBackgroundPaint.setColor(node.iconTint != 0 ? node.iconTint : 0xFF666666);
                for (int dot = -1; dot <= 1; dot++) {
                    float y = cy + dot * gap;
                    canvas.drawCircle(cx, y, radius, sceneBackgroundPaint);
                }
            }
        }
        // 遮罩跟随抽屉右边缘推进，滑入过程中才不会有白洞或提前压暗。
        // 透明度按展开比例线性增长（直装 DrawerLayout 的 scrim 就是随滑动淡入）。
        int drawerEdge = drawerEdgePx();
        if (drawerEdge > 0 && drawerEdge < getWidth()) {
            SceneDecoder.Node drawerNode = openDrawerNode();
            final int panelWidth = drawerNode == null ? 0
                    : Math.max(1, drawerNode.bounds[2] - drawerNode.bounds[0]);
            // 0x99 = 153：与直装 scrim 封顶不透明度一致。必须写成 153f，
            // 0x73f 这类写法在 Java 里是整数，会提前顶到满值。
            final int scrimAlpha = panelWidth == 0 ? 0x99
                    : Math.max(0, Math.min(0x99,
                            Math.round(153f * Math.min(1f, drawerEdge / (float) panelWidth))));
            drawerScrimPaint.setColor(scrimAlpha << 24);
            canvas.drawRect(drawerEdge, 0, getWidth(), getHeight(),
                    drawerScrimPaint);
        }
        drawDialogLayers(canvas);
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

    /**
     * Dialog / Popup 叠加层：遮罩 → 卡片底板 → 该层节点重绘。
     *
     * <p>此前遮罩画在 {@link #onDraw} 末尾，而页面内容由画布带（子视图）在
     * {@link #dispatchDraw} 里绘制，子视图永远在上，遮罩被整层盖掉 —— 实测弹窗
     * 出来了但页面亮度毫无变化、也没有卡片底板。这里改成在子视图之后按层序号
     * 叠加：先铺遮罩，再给窗口根节点补一块白色圆角底板，最后把该层节点重绘一遍，
     * 保证弹窗内容在遮罩之上。
     */
    private void drawDialogLayers(Canvas canvas) {
        if (frame == null || frame.layers.isEmpty()) return;
        sceneBackgroundPaint.setStyle(android.graphics.Paint.Style.FILL);
        for (SceneDecoder.Layer layer : frame.layers) {
            if (layer.dim <= 0f) continue;
            final int alpha = Math.max(0, Math.min(255, Math.round(layer.dim * 255f)));
            sceneBackgroundPaint.setColor(Color.argb(alpha, 0, 0, 0));
            SceneDecoder.Node root = node(layer.rootId);
            float left = 0f, top = 0f, right = getWidth(), bottom = getHeight();
            float[] card = dialogCardRect(root);
            if (card == null) {
                canvas.drawRect(left, top, right, bottom, sceneBackgroundPaint);
                continue;
            }
            // 绕着卡片画四块遮罩：只用一个 canvas 变换，不依赖 clipRegion（硬件
            // 加速下不可靠），也不重绘该层节点（画布带里的坐标是带内局部系）。
            canvas.drawRect(0f, 0f, getWidth(), card[1], sceneBackgroundPaint);
            canvas.drawRect(0f, card[3], getWidth(), getHeight(), sceneBackgroundPaint);
            canvas.drawRect(0f, card[1], card[0], card[3], sceneBackgroundPaint);
            canvas.drawRect(card[2], card[1], getWidth(), card[3], sceneBackgroundPaint);
            // 注意：弹窗内容（TextView/Button）是宿主物化视图，属于子视图，绘制
            // 发生在 super.dispatchDraw 里；这里只能补遮罩，不能再用不透明卡片
            // 盖住它们（否则弹窗内容消失）。卡片底板因此留在 onDraw。
        }
    }

    /**
     * 当前最上层的叠加层（Dialog kind=3 / PopupWindow·PopupMenu kind=2）。
     *
     * <p>此前只认 {@code dim>0} 的 Dialog，浮层（PopupMenu / PopupWindow）没有
     * 卡片底板，直接平铺在页面内容上。这里按层类型取最上层叠加窗口，卡片与
     * 挖洞逻辑对二者统一生效。
     */
    private SceneDecoder.Layer cachedOverlayLayer;
    private SceneDecoder.Frame cachedOverlayFrame;
    private boolean cachedOverlayComputed;

    private SceneDecoder.Layer activeDialogLayer() {
        if (frame == null) return null;
        // 按帧缓存：这个函数在逐节点循环里被反复调用（含 coveredByDialog），
        // 每次重扫层表会把打开抽屉那一帧拖到几十毫秒。
        if (cachedOverlayFrame == frame && cachedOverlayComputed) {
            return cachedOverlayLayer;
        }
        SceneDecoder.Layer top = null;
        for (SceneDecoder.Layer layer : frame.layers) {
            if (layer.kind != 2 && layer.kind != 3) continue;
            if (layer.rootId == 0) continue;
            if (top == null || layer.zOrder >= top.zOrder) top = layer;
        }
        cachedOverlayLayer = top;
        cachedOverlayFrame = frame;
        cachedOverlayComputed = true;
        return top;
    }

    /**
     * 弹窗卡片"挖洞"矩形：下层节点落在卡片范围内时要把这块裁掉。
     *
     * <p>卡片底板画在 {@link #onDraw}、页面内容由画布带（子视图）绘制，两者无法
     * 靠绘制顺序分开，只能在画下层节点时把卡片区域裁掉，否则页面按钮会从卡片
     * 里透出来（实测 SHOW POPUPMENU / SHOW POPUPWINDOW 透在弹窗上）。
     */
    android.graphics.RectF dialogHoleFor(SceneDecoder.Node node) {
        SceneDecoder.Layer layer = activeDialogLayer();
        if (layer == null || node == null || node.layerId == layer.layerId) return null;
        float[] card = dialogCardRect(node(layer.rootId));
        if (card == null) return null;
        float[] origin = absoluteOrigin(node);
        final float left = origin[0];
        final float top = origin[1];
        final float right = left + (node.bounds[2] - node.bounds[0]);
        final float bottom = top + (node.bounds[3] - node.bounds[1]);
        if (right <= card[0] || left >= card[2] || bottom <= card[1] || top >= card[3]) {
            return null;
        }
        return new android.graphics.RectF(card[0], card[1], card[2], card[3]);
    }

    /** 宿主物化控件是否被弹窗卡片覆盖（覆盖则隐藏，它不受画布裁剪约束）。 */
    private boolean coveredByDialog(SceneDecoder.Node node) {
        SceneDecoder.Layer layer = activeDialogLayer();
        if (layer == null || node == null || node.layerId == layer.layerId) return false;
        float[] card = dialogCardRect(node(layer.rootId));
        if (card == null) return false;
        float[] origin = absoluteOrigin(node);
        final float left = origin[0];
        final float top = origin[1];
        final float right = left + (node.bounds[2] - node.bounds[0]);
        final float bottom = top + (node.bounds[3] - node.bounds[1]);
        return right > card[0] && left < card[2] && bottom > card[1] && top < card[3];
    }

    /** 弹窗卡片矩形（绝对坐标，含 2px 外扩）；无窗口根时返回 null。 */
    private float[] dialogCardRect(SceneDecoder.Node root) {
        if (root == null) return null;
        final float w = root.bounds[2] - root.bounds[0];
        final float h = root.bounds[3] - root.bounds[1];
        if (w <= 0f || h <= 0f) return null;
        float[] origin = absoluteOrigin(root);
        return new float[] {origin[0] - 2f, origin[1] - 2f, origin[0] + w + 2f, origin[1] + h + 2f};
    }

    private int openDrawerWidth() {
        SceneDecoder.Node drawer = openDrawerNode();
        return drawer == null ? 0 : drawer.bounds[2] - drawer.bounds[0];
    }

    /**
     * 当前帧的抽屉节点缓存：openDrawerNode 是三层全树扫描，逐节点调用会明显卡顿。
     *
     * <p>缓存按 frame 实例校验，不能用布尔标志：enrichHostBackedText 期间会
     * 临时把 frame 换成探针快照再还原，布尔标志会在那段窗口里把「没有抽屉」
     * 缓存下来，之后整帧都判定抽屉不存在（实测 drawerId=-1、内容不裁剪、
     * 抽屉面板只露一条边）。
     */
    private SceneDecoder.Node cachedDrawerNode;
    private SceneDecoder.Frame cachedDrawerFrame;

    private SceneDecoder.Node openDrawerNode() {
        if (frame == null) return null;
        if (cachedDrawerFrame == frame) return cachedDrawerNode;
        cachedDrawerNode = findOpenDrawerNode();
        cachedDrawerFrame = frame;
        return cachedDrawerNode;
    }

    private SceneDecoder.Node findOpenDrawerNode() {
        int viewportWidth = Math.max(1, frame.viewportWidth);
        int viewportHeight = Math.max(1, frame.viewportHeight);
        // 只看 DrawerLayout 的子节点：此前按「x=0 + 接近满高的窄面板」在全树里
        // 匹配，内容区的纵向容器也会命中，于是内容宿主控件被误判为「被抽屉覆盖」
        // 而整体隐藏（实测 hostVisible 掉到 0~6、切段后整屏空白、Selection 段
        // 控件不可见）。抽屉一定是 DrawerLayout 的直接子节点。
        for (SceneDecoder.Layer layer : frame.layers) {
            for (SceneDecoder.Node parent : frame.nodes) {
                if (parent.className == null
                        || !parent.className.contains("DrawerLayout")) continue;
                for (SceneDecoder.Node node : frame.nodes) {
                    if (node.parentId != parent.objectId || !isVisible(node)) continue;
                    int width = node.bounds[2] - node.bounds[0];
                    int height = node.bounds[3] - node.bounds[1];
                    // 滑入期间面板左边界是负的（还未到位），但右边界已经进屏：
                    // 要求 bounds[0]==0 会让宿主在整段滑动里"看不见"抽屉，
                    // 遮挡层与裁剪只能等完全打开才生效（直装是即刻生效）。
                    // 完全收起时 bounds[2]==0，仍不会误判。
                    if (node.bounds[0] <= 0 && node.bounds[2] > 0 && width >= 120
                            && width < viewportWidth
                            && height >= viewportHeight * 9 / 10) {
                        return node;
                    }
                }
            }
            // 兼容无 DrawerLayout 的场景：保持原有根层匹配作为兜底。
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

    /**
     * 模态拦截：叠加层（Dialog/Popup）打开且触摸落在其卡片内时，跳过子 View
     * 分发直接走本视图的命中与语义回灌。
     *
     * <p>页面按钮与弹窗按钮都是宿主物化控件（真子 View），默认由子 View 自己
     * 消费触摸，结果是点弹窗的 DISMISS 却触发了页面上的 SHOW POPUPMENU
     * （实测日志：DOWN 命中 overlay=9823/k3 的 Button，随后仍弹出菜单）。
     */
    /** 本次手势是否被叠加层捕获（DOWN 时决定，整段手势粘滞）。 */
    private boolean modalGesture;
    /** 该手势锁定的叠加层 id（DOWN 时记录，整段手势以它为准）。 */
    private int modalLayerId;

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        if (frame != null && event != null) {
            final int action = event.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN) {
                modalGesture = false;
                SceneDecoder.Layer overlay = activeDialogLayer();
                SceneDecoder.Node root = overlay == null ? null : node(overlay.rootId);
                float[] card = root == null ? null : dialogCardRect(root);
                if (card != null && event.getX() >= card[0] && event.getX() <= card[2]
                        && event.getY() >= card[1] && event.getY() <= card[3]) {
                    modalGesture = true;
                    modalLayerId = overlay.layerId;
                }
            }
            // 手势粘滞：DOWN 落在叠加层卡片内后，整段手势都由本视图处理。
            // 否则弹窗在 UP 之前被 dismiss 掉时，卡片矩形消失，同一次手势的
            // UP 会落到下层页面控件上（实测点了 DISMISS 之后又弹出页面菜单）。
            if (modalGesture) {
                // 模态手势内只允许派发到被锁定的那一层：拦截条件成立但命中的
                // 若是别层节点（id 位移后可能撞上登记表旧条目），就只吞掉、
                // 不派发——实测未加此限制时点弹窗会触发页面上的 PopupMenu。
                boolean handled = onTouchEvent(event);
                if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                    modalGesture = false;
                }
                return handled;
            }
        }
        return super.dispatchTouchEvent(event);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (frame == null) return false;
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_MOVE) {
            float dx = event.getX() - downX;
            float dy = event.getY() - downY;
            int slop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
            // 纵向拖动滚动内容。内容由各 band 子视图自行绘制，必须让 band 失效
            // 才会重绘（只 invalidate 本视图不会更新画面）。
            if (openDrawerNode() == null && Math.abs(dy) > Math.abs(dx)
                    && Math.abs(dy) > slop) {
                final int maxScroll = scrollContainerMax();
                if (maxScroll > 0) {
                    int next = sceneScrollY + (int) (lastMoveY - event.getY());
                    next = Math.max(0, Math.min(maxScroll, next));
                    if (next != sceneScrollY) {
                        int scrollDelta = next - sceneScrollY;
                        sceneScrollY = next;
                        pressedHostClickObjectId = 0;
                        shiftScrollBoundHostViews(scrollDelta);
                        invalidateBands(new android.graphics.Rect(0, 0, getWidth(), getHeight()));
                        // 直装里这段拖动由外层 ScrollView 吃掉（嵌套滚动：父容器
                        // 能滚时子容器不动）。宿主的滚动是纯本地的，若继续把原始
                        // 触摸下发给 guest，guest 侧的 RecyclerView 会自己再滚一次
                        // （实测行内容整体上移 75px、首行标题被裁）。因此一旦宿主
                        // 真的滚动了，就给 guest 发一次 CANCEL 并停止后续下发。
                        if (!scrollGestureConsumed) {
                            scrollGestureConsumed = true;
                            dispatchRawTouchCancel(event);
                        }
                    }
                }
            }
            lastMoveY = event.getY();
            if (velocityTracker != null) velocityTracker.addMovement(event);
            if (dx * dx + dy * dy > slop * slop) {
                removeCallbacks(longPress);
                pressedLongObjectId = 0;
            }

        }
        if (action == MotionEvent.ACTION_DOWN) {
            downX = event.getX();
            downY = event.getY();
            lastMoveY = downY;
            flingVelocity = 0f;
            scrollGestureConsumed = false;
            removeCallbacks(flingStep);
            if (velocityTracker == null) {
                velocityTracker = android.view.VelocityTracker.obtain();
            } else {
                velocityTracker.clear();
            }
            velocityTracker.addMovement(event);
            longPressFired = false;
            pressedHostClickObjectId = 0;
            pressedNavObjectId = 0;
            // 存在叠加层（Dialog / PopupWindow / PopupMenu）时只在该层内命中：
            // 此前逐层往下试探，弹窗内部点不中就会落到下层页面，实测点弹窗的
            // DISMISS 反而把页面上的 SHOW POPUPMENU 点开了。
            SceneDecoder.Layer overlayLayer = activeDialogLayer();
            for (int i = frame.layers.size() - 1; i >= 0; i--) {
                SceneDecoder.Layer layer = frame.layers.get(i);
                if (overlayLayer != null && layer.layerId != overlayLayer.layerId) continue;
                SceneDecoder.Node root = node(layer.rootId);
                SceneDecoder.Node hit = root == null ? null
                        : hitNode(root, new Matrix(), event.getX(), event.getY());
                if (hit != null) {
                    // 叠加层内的宿主节点即便没带 CLICKABLE 标志也要可派发：弹窗
                    // 里的 Button 命中正确，却因为 flags 缺位而让
                    // pressedHostClickObjectId 保持 0，点击最终没到 guest
                    // （实测点 DISMISS 无 DexVmClick 记录）。
                    final boolean clickableNode =
                            hit.kind == SceneDecoder.NODE_HOST_VIEW
                                    && ((hit.flags & SceneDecoder.FLAG_CLICKABLE) != 0
                                            || (overlayLayer != null
                                                    && hit.layerId == overlayLayer.layerId));
                    if (clickableNode && hit.layerId == modalLayerId) {
                        pressedHostClickObjectId = hit.objectId;
                    }
                    // 抽屉内点击：菜单行是文本节点，没带 CLICKABLE 位，按上面的
                    // 判定会被丢弃 —— guest 侧 OnClickListener 永不触发，抽屉也
                    // 不会关闭，内容区宿主控件于是长期不可见（实测切段后空白、
                    // hostVisible 掉到 0~16）。抽屉打开时把命中节点按对象点击回灌。
                    if (pressedHostClickObjectId == 0 && hit.objectId != 0) {
                        SceneDecoder.Node drawerNode = openDrawerNode();
                        if (drawerNode != null) {
                            SceneDecoder.Node cursor = hit;
                            for (int depth = 0; cursor != null && depth < 128; depth++) {
                                if (cursor.objectId == drawerNode.objectId) {
                                    pressedHostClickObjectId = hit.objectId;
                                    break;
                                }
                                if (cursor.parentId == 0xFFFFFFFF) break;
                                cursor = node(cursor.parentId);
                            }
                        }
                    }
                    // 汉堡导航图标：图标由宿主 dispatchDraw 画，guest 侧没有对应的
                    // 子 View，命中判定只能在这里做。AOSP 里导航按钮是一个约等于
                    // Toolbar 高度的方形热区，落在热区内按下时改走抽屉语义通道，
                    // 并且不再触发 Toolbar 自身的点击（否则会同时冒泡成对象点击）。
                    if (hit.navIcon) {
                        final int navHeight = hit.bounds[3] - hit.bounds[1];
                        float[] navOrigin = absoluteOrigin(hit);
                        if (navHeight > 0
                                && event.getX() >= navOrigin[0]
                                && event.getX() <= navOrigin[0] + navHeight
                                && event.getY() >= navOrigin[1]
                                && event.getY() <= navOrigin[1] + navHeight) {
                            pressedNavObjectId = hit.objectId;
                            pressedHostClickObjectId = 0;
                        }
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
            // 抬手时按速度启动惯性滚动（跟手滚动 → fling 衰减）。
            if (velocityTracker != null) {
                velocityTracker.addMovement(event);
                velocityTracker.computeCurrentVelocity(1000);
                final float vy = velocityTracker.getYVelocity();
                velocityTracker.recycle();
                velocityTracker = null;
                if (action == MotionEvent.ACTION_UP
                        && Math.abs(vy) > 200f && openDrawerNode() == null) {
                    flingVelocity = vy;
                    postOnAnimation(flingStep);
                }
            }
        }
        // 汉堡点击：抬指在容差内就按「打开抽屉」下发（与侧滑同一条语义通道）。
        if (action == MotionEvent.ACTION_UP && pressedNavObjectId != 0) {
            final float navDx = event.getX() - downX;
            final float navDy = event.getY() - downY;
            final int navSlop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
            if (navDx * navDx + navDy * navDy <= navSlop * navSlop) {
                final int drawerId = drawerObjectId();
                if (drawerId != 0) {
                    NativeBridge.nativeDispatchViewDrawer(drawerId, true);
                }
            }
            pressedNavObjectId = 0;
        }
        if (action == MotionEvent.ACTION_CANCEL) pressedNavObjectId = 0;
        if (!scrollGestureConsumed) dispatchRawTouch(event);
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
                // 点中抽屉项后按 AOSP 语义关闭抽屉：guest 的 closeDrawer 在 VM 里
                // 不产状态，抽屉节点会一直被判定为打开，内容区随之被整体隐藏。
                if (openDrawerNode() != null) {
                    final int openDrawerId = drawerObjectId();
                    if (openDrawerId != 0) {
                        NativeBridge.nativeDispatchViewDrawer(openDrawerId, false);
                        drawerClosedAtMs = android.os.SystemClock.uptimeMillis();
                    }
                }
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
        // 模态手势（DOWN 落在弹窗卡片内）不再把原始触摸下发给 guest 主树。
        // guest 的原始派发只走主窗口树，弹窗内容是独立窗口根、根本不在其中，
        // 于是同一次手势会命中弹窗下方重叠的页面控件：实测点弹窗的 Dismiss，
        // 主树里坐标重叠的 "Show PopupMenu" 按钮被派发，弹出 Copy/Share/Delete
        // 菜单而弹窗不关。弹窗内的点击已由对象点击语义通道覆盖。
        if (modalGesture) return;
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

    /**
     * 宿主接管滚动时给 guest 发一次 ACTION_CANCEL，让 guest 侧已经进入拖动态的
     * 控件（RecyclerView / 内部 ScrollView）干净地收尾，之后不再下发本次手势。
     */
    private void dispatchRawTouchCancel(MotionEvent source) {
        if (modalGesture || source == null) return;
        MotionEvent cancel = MotionEvent.obtain(source);
        try {
            cancel.setAction(MotionEvent.ACTION_CANCEL);
            dispatchRawTouch(cancel);
        } finally {
            cancel.recycle();
        }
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
            // surface/plugin 是真 View，不受画布 clip 约束，只按节点自身
            // FLAG_VISIBLE 判可见。所属 section 变 GONE 后它们仍会画在原处：
            // 实测切到 Selection/组件实验室/动画三页，底部都还露着 Basics 段
            // 的 "Offline WebView"。这里按祖先链的有效可见性一并隐藏。
            if (!effectivelyVisible(node)) view.setVisibility(INVISIBLE);
        }
        rebuildRenderBands(wanted);
        // 画布带重建后会把 surface/plugin 视图压到后面：WebView 因而只看到
        // 白色背景（实测载荷已送达、控件已创建，画面却全空）。重新提到最前。
        for (GuestSurfaceHostView surface : surfaceViews.values()) {
            if (surface.getParent() == this) surface.bringToFront();
        }
        refreshScrollBoundHostViews();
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
            "android.widget.LinearLayout",
            // 选择类叶子控件：此前不在白名单，全部降级成 FrameLayout 容器，
            // 结果是 Selection 段只剩文字标签、方框/圆点/开关/轨道/星级全无。
            "android.widget.CheckBox",
            "android.widget.RadioButton",
            "android.widget.ToggleButton",
            "android.widget.CheckedTextView",
            "android.widget.SeekBar",
            "android.widget.RatingBar",
            "android.widget.ImageButton",
            "android.widget.DatePicker",
            // 高级控件段：guest 侧只有状态面，绘制全靠宿主平台控件。
            "android.widget.NumberPicker",
            "android.widget.CalendarView",
            "android.widget.SearchView"));

    private static String hostClassFor(SceneDecoder.Node node) {
        // scene_protocol 下发的是简单类名（ClassNameEndsWith 口径，如 "TextView"）；
        // 这里补成 android.widget.* 全限定名再比对白名单。
        String name = node.className;
        if (name != null && name.length() > 0) {
            if (name.indexOf('.') < 0) name = "android.widget." + name;
            if (HOST_MATERIALIZABLE.contains(name)) return name;
            // 主题化的按钮变体（MaterialButton/AppCompatButton）不在白名单里，
            // 但语义就是平台 Button：按其基类物化，让 Material 背景/圆角由平台画。
            if (name.endsWith("MaterialButton") || name.endsWith("AppCompatButton")
                    || name.endsWith("Button")) {
                return "android.widget.Button";
            }
            // 输入类变体（AutoCompleteTextView / MultiAutoCompleteTextView /
            // TextInputEditText）此前不在白名单，全部降级成 FrameLayout 容器：
            // 节点既没有宿主文本、画布也不为 kHostView 画文本，组件实验室的
            // "主线, 支线" 整行空白（直装是带下划线的输入框）。按平台输入类物化。
            if (name.endsWith("AutoCompleteTextView")) {
                return "android.widget.AutoCompleteTextView";
            }
            if (name.endsWith("EditText")) return "android.widget.EditText";
            if (name.endsWith("TextView")) return "android.widget.TextView";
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
            // ProgressBar 必须按横向样式构造：createView 走的是无 style 的默认
            // 构造器，物化出来是圆形转圈（实测直装是主题绿横向条、桥接版是蓝色
            // 小圆圈）。这里直接建横向实例并登记到合成句柄表。
            if ("android.widget.ProgressBar".equals(className)) {
                android.widget.ProgressBar bar = new android.widget.ProgressBar(
                        getContext(), null, android.R.attr.progressBarStyleHorizontal);
                bar.setMax(100);
                if (syntheticHandle != 0) syntheticHostViews.put(syntheticHandle, bar);
                return bar;
            }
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
                applyHostBackground(view, node);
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
        // 文字对齐：场景帧带着 guest 的 mGravity（kPropGravity），但此前从未写到
        // 宿主控件上，物化出来的 TextView 一律停在默认左上对齐 —— 抽屉菜单行在
        // guest 里是居中，桥接下却全部左靠。0 表示帧里没带该属性，不覆盖。
        if (node.textGravity != 0 && text.getGravity() != node.textGravity) {
            text.setGravity(node.textGravity);
        }
        // Button 的 allCaps：直装侧由平台 Material 主题的 buttonStyle 施加
        // （api21+ 默认 textAllCaps=true），而宿主物化出的 Button 用宿主主题，
        // 结果是同一份布局直装显示 "SHOW VM DIALOG"、桥接显示 "Show VM dialog"。
        // 场景帧不携带该变换，这里按 guest 的 Button 类型对齐 AOSP 默认。

        // 内距：场景帧此前完全不携带 padding，宿主控件只能贴在节点左上角，
        // 实测抽屉菜单项文字内距直装 64px、桥接 0px。这里按场景值设置。
        if (node.padding[0] != text.getPaddingLeft()
                || node.padding[1] != text.getPaddingTop()
                || node.padding[2] != text.getPaddingRight()
                || node.padding[3] != text.getPaddingBottom()) {
            text.setPadding(node.padding[0], node.padding[1],
                    node.padding[2], node.padding[3]);
        }
        // 单行语义按"文本是否真的放得下一行"判断，而不是按节点高度。
        // 旧判据（高度只够一行就强制单行）在半宽卡片上错得离谱：guest 已经
        // 折成两行并被卡片高度裁掉，宿主却把第二行整行丢掉、在第一行中间横向
        // 切断（实测 "Guest thread completed" 显示成 "Guest thread comp"，而
        // 直装是按词折行后显示 "Guest thread"）。
        if (node.text != null && node.text.length() > 0 && node.textSize > 0f
                && !(view instanceof android.widget.EditText)) {
            final int nodeWidth = node.bounds[2] - node.bounds[0];
            final int avail = nodeWidth - node.padding[0] - node.padding[2];
            boolean singleLine;
            if (avail > 0) {
                android.text.TextPaint probe = new android.text.TextPaint();
                probe.setTextSize(node.textSize);
                if (node.textStyle != 0) {
                    // 与下方 applyHostWidgetState 写进控件的字形保持同一口径，
                    // 否则粗体文本会被量窄、误判成"放得下一行"。
                    probe.setTypeface((node.textStyle & android.graphics.Typeface.BOLD) != 0
                            ? android.graphics.Typeface.DEFAULT_BOLD
                            : android.graphics.Typeface.DEFAULT);
                }
                singleLine = node.text.indexOf('\n') < 0
                        && probe.measureText(node.text) <= avail + 0.5f;
            } else {
                // 宽度未知时退回旧的高度判据，避免把本该单行的节点放开折行。
                final int nodeHeight = node.bounds[3] - node.bounds[1];
                singleLine = nodeHeight > 0
                        && nodeHeight <= (int) Math.ceil(node.textSize * 1.75f) + 4;
            }
            // 这些 setter 内部会走 setInputType/requestLayout：每帧对上百个
            // TextView 无条件调用，就是打开抽屉那一下卡顿的来源。只在状态
            // 确实不同时才写。
            if (singleLine) {
                if (text.getMaxLines() != 1) text.setSingleLine(true);
                if (text.getEllipsize() != null) text.setEllipsize(null);
            } else if (text.getMaxLines() == 1) {
                text.setSingleLine(false);
            }
        }
    }

    /**
     * 把场景节点的背景实心色贴到宿主控件（不限于 TextView）。
     *
     * <p>guest 侧背景只有两个来源会落到场景帧：{@code setBackgroundColor(...)}
     * 与 XML 内联 {@code android:background="#AARRGGBB"}，两者最终都是
     * node.backgroundColor。此前背景只在 TextView 分支贴过，容器型控件
     * （组件实验室页两张 0dp+weight 卡片）物化成 FrameLayout 后没有底色。
     * alpha 为 0 表示 guest 没设背景，交给画布带绘制，这里不覆盖。
     */
    private void applyHostBackground(View view, SceneDecoder.Node node) {
        if (view == null) return;
        final int bgColor = node.backgroundColor;
        if (bgColor == 0) return;
        android.graphics.drawable.Drawable background = view.getBackground();
        final int currentBg = background instanceof android.graphics.drawable.ColorDrawable
                ? ((android.graphics.drawable.ColorDrawable) background).getColor() : 0;
        if (currentBg != bgColor) {
            view.setBackgroundColor(bgColor);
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
                    if (view != null) {
                        probeMaterialized++;
                        // 新物化的控件同样要下发样式/背景：此前只有复用分支调用
                        // applyTextViewStyle，导致首帧创建的宿主 TextView 停留在
                        // 默认字号/默认折行设置（实测行内文本被折成两行后裁掉）。
                        syncHostViewText(view, node);
                        applyHostBackground(view, node);
                    }
                } else {
                    probeAttached++;
                    // 复用已有宿主控件时保持 guest 文本与宿主一致（先前只在物化
                    // 那一次推文本，后续帧的 setText 不会到宿主）。节点实例与
                    // 上一帧相同说明这一帧没变，跳过重复下发。
                    if (appliedNodeInstances.get(node.objectId) != node) {
                        syncHostViewText(view, node);
                        applyHostBackground(view, node);
                    }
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
            } else {
                positionNestedHostView(view, node, hostAncestor, wantedViews);
            }
            final boolean sameInstance = appliedNodeInstances.get(node.objectId) == node;
            if (!sameInstance) applyHostWidgetState(view, node);
            // 叠加层的控件必须提到最前：页面按钮与弹窗按钮都是宿主物化控件，
            // 触摸由子 View 自己接收，顺序不对就会出现"点弹窗按钮却点开页面
            // 按钮"（实测点 DISMISS 触发了 SHOW POPUPMENU）。
            SceneDecoder.Layer overlayLayer = activeDialogLayer();
            if (overlayLayer != null && node.layerId == overlayLayer.layerId
                    && view.getParent() == this) {
                view.bringToFront();
            }
            // 模态期间下层宿主控件必须不可点击：它们是真 View，会在子 View 分发
            // 阶段先吃掉触摸（实测点弹窗的 DISMISS，触摸被页面上的
            // SHOW POPUPMENU 按钮接收并弹出菜单）。
            final boolean covered = overlayLayer != null
                    && node.layerId != overlayLayer.layerId;
            final boolean clickable = (node.flags & SceneDecoder.FLAG_CLICKABLE) != 0;
            if (view.isClickable() != (clickable && !covered)) {
                view.setClickable(clickable && !covered);
            }
            boolean visible = effectivelyVisible(node);
            // 输入焦点在 guest 的编辑覆盖层（GuestEditorView）上时，宿主物化的
            // 输入控件必须隐藏：两者会同时画同一段文本（直装只有一个输入框）。
            if (visible && isEditorBound(node.objectId)) visible = false;
            // 被弹窗卡片覆盖的下层宿主控件要隐藏：它是真 View，画在卡片之上
            // （卡片在 onDraw），不隐藏就会从弹窗里透出来。
            if (visible && coveredByDialog(node)) visible = false;
            // 滚动后已完全移出内容可视区的宿主控件要隐藏：真实 View 只做平移，
            // 不会被 band 的 clipRect 裁掉，留着会画到工具栏之上。
            if (visible && sceneScrollY > 0) {
                android.graphics.Rect clip = contentScrollClipFor(node);
                if (clip != null) {
                    float[] nodeOrigin = absoluteOrigin(node);
                    int nodeBottom = (int) nodeOrigin[1]
                            + (node.bounds[3] - node.bounds[1]);
                    if (nodeBottom <= clip.top) visible = false;

                }
            }
            // 抽屉打开时不再整体隐藏内容：直装里内容在遮罩下依然可见，只是被
            // 抽屉面板盖住。这里改为按抽屉右边缘裁剪宿主控件——落在抽屉里的
            // 那部分不画，右侧保留（此前设 INVISIBLE 会让整片内容消失）。
            final int drawerEdge = drawerEdgePx();
            if (drawerEdge > 0 && !isInsideDrawer(node)) {
                if (visible) {
                    float[] nodeOrigin = absoluteOrigin(node);
                    final int viewWidth = view.getWidth() > 0
                            ? view.getWidth()
                            : Math.max(1, node.bounds[2] - node.bounds[0]);
                    final int localLeft = Math.round(drawerEdge - nodeOrigin[0]);
                    if (localLeft >= viewWidth) {
                        visible = false;
                    } else if (localLeft > 0) {
                        android.graphics.Rect clip = new android.graphics.Rect(
                                localLeft, 0, viewWidth, Math.max(1, view.getHeight()));
                        if (!clip.equals(view.getClipBounds())) view.setClipBounds(clip);
                    }
                }
            } else if (view.getParent() != this && view.getClipBounds() != null) {
                // 嵌套在其它宿主控件里的视图由 positionNestedHostView 定位、不下发
                // 裁剪：必须清掉它此前作为根挂载时留下的 clipBounds，否则滚动几轮
                // 后会带着过期裁剪整块被裁空（实测全部文字消失）。
                view.setClipBounds(null);
            }
            // 根挂载视图（view.getParent() == this）在抽屉关闭时绝不能清空 clipBounds：
            // positionProxy 刚按祖先边界下发的裁剪必须保留，否则子项会越出父容器——
            // 实测 RecyclerView 末行的副标题画到下一段标题上（直装被 RecyclerView
            // 底边裁掉）。
            view.setVisibility(visible ? VISIBLE : INVISIBLE);
            view.setAlpha(node.alpha);
            if (view instanceof TextView && node.textStyle != 0) {
                android.graphics.Typeface base =
                        (node.textStyle & android.graphics.Typeface.BOLD) != 0
                                ? android.graphics.Typeface.DEFAULT_BOLD
                                : android.graphics.Typeface.DEFAULT;
                android.graphics.Typeface current = ((TextView) view).getTypeface();
                if (current == null || current.getStyle() != node.textStyle) {
                    ((TextView) view).setTypeface(base, node.textStyle);
                }
            }
            appliedNodeInstances.put(node.objectId, node);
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

    /**
     * 嵌套宿主子控件定位。
     *
     * <p>此前嵌套分支只设置可见性/透明度，从不写尺寸与坐标，子控件停在
     * FrameLayout 默认的 0 尺寸、0 原点——实测 Selection 段的勾选框、单选圆点、
     * 开关轨道、进度条、星级全都不显示（不是被隐藏，而是根本没有布局）。
     * 这里按节点的绝对原点相对宿主祖先定位，并下发场景尺寸。
     */
    /**
     * 控件状态回灌：把场景里的勾选/进度/星级推到宿主真实控件。
     *
     * <p>此前只物化了控件本体，状态从未下发，于是 CheckBox 一直是空框、
     * SeekBar 停在 0、RatingBar 总是默认 5 颗空星。
     */
    private void applyHostWidgetState(View view, SceneDecoder.Node node) {
        if (view == null || node == null) return;
        if (node.accentColor != 0) applyHostAccentColor(view, node.accentColor);
        if (view instanceof android.widget.CheckedTextView) {
            android.widget.CheckedTextView checked = (android.widget.CheckedTextView) view;
            if (checked.isChecked() != node.checked) checked.setChecked(node.checked);
            // 勾选标记来自宿主主题的 checkMark；若主题缺失则显式补一个，
            // 否则 setChecked 只改状态、画面上仍然没有对勾。
            if (node.checked && checked.getCheckMarkDrawable() == null) {
                checked.setCheckMarkDrawable(
                        getContext().getDrawable(android.R.drawable.checkbox_on_background));
            }
            return;
        }
        if (view instanceof android.widget.CompoundButton) {
            boolean checked = node.checked;
            if (((android.widget.CompoundButton) view).isChecked() != checked) {
                ((android.widget.CompoundButton) view).setChecked(checked);
            }
            return;
        }
        if (view instanceof android.widget.RatingBar) {
            android.widget.RatingBar bar = (android.widget.RatingBar) view;
            int stars = node.numStars > 0 ? node.numStars : 5;
            if (bar.getNumStars() != stars) bar.setNumStars(stars);
            if (Math.abs(bar.getRating() - node.rating) > 0.01f) bar.setRating(node.rating);
            return;
        }
        if (view instanceof android.widget.NumberPicker) {
            // guest 侧 setMinValue(1)/setMaxValue(9)/setValue(5) 之前完全丢失，
            // 物化出来的平台滚轮停在默认的 0。
            android.widget.NumberPicker picker = (android.widget.NumberPicker) view;
            // 最小值借 num_stars 槽下发（NumberPicker 不用星级）。
            if (node.numStars > 0 && picker.getMinValue() != node.numStars) {
                picker.setMinValue(node.numStars);
            }
            if (node.progressMax > 0 && picker.getMaxValue() != node.progressMax) {
                picker.setMaxValue(node.progressMax);
            }
            if (picker.getValue() != node.progress
                    && node.progress >= picker.getMinValue()
                    && node.progress <= picker.getMaxValue()) {
                picker.setValue(node.progress);
            }
            return;
        }
        if (view instanceof android.widget.SearchView) {
            // 提示词经 kPropText 下发（见 ui_bridge_protocol 的 mQueryHint 导出）。
            if (node.text != null && node.text.length() > 0) {
                android.widget.SearchView search = (android.widget.SearchView) view;
                CharSequence current = search.getQueryHint();
                if (current == null || !node.text.contentEquals(current)) {
                    search.setQueryHint(node.text);
                }
            }
            return;
        }
        if (view instanceof android.widget.CalendarView) {
            // 日期经协议按"天"下发（int32 槽），这里乘回毫秒。
            android.widget.CalendarView calendar = (android.widget.CalendarView) view;
            final long date = (long) node.progress * 86400000L;
            if (date > 0L && calendar.getDate() != date) calendar.setDate(date);
            return;
        }
        if (view instanceof android.widget.ProgressBar) {
            android.widget.ProgressBar bar = (android.widget.ProgressBar) view;
            int max = node.progressMax > 0 ? node.progressMax : 100;
            if (bar.getMax() != max) bar.setMax(max);
            if (bar.getProgress() != node.progress) bar.setProgress(node.progress);
        }
    }

    /**
     * 主题强调色回灌。
     *
     * <p>Switch 轨道/滑块、ProgressBar 进度、SeekBar 进度与滑块都由宿主平台控件
     * 自己绘制，取的是宿主 App 主题的 colorAccent（系统蓝）。guest 主题是绿色，
     * 不回灌就整段颜色不对：直装上这些控件一律是绿色。
     */
    private void applyHostAccentColor(View view, int accent) {
        if (android.os.Build.VERSION.SDK_INT < 21) return;
        int track = blendOnWhite(accent, 0.45f);
        if (view instanceof android.widget.Switch) {
            android.widget.Switch toggle = (android.widget.Switch) view;
            toggle.setThumbTintList(android.content.res.ColorStateList.valueOf(accent));
            toggle.setTrackTintList(android.content.res.ColorStateList.valueOf(track));
            return;
        }
        if (view instanceof android.widget.ProgressBar) {
            android.widget.ProgressBar bar = (android.widget.ProgressBar) view;
            bar.setProgressTintList(android.content.res.ColorStateList.valueOf(accent));
            bar.setIndeterminateTintList(android.content.res.ColorStateList.valueOf(accent));
            bar.setProgressBackgroundTintList(android.content.res.ColorStateList.valueOf(track));
            return;
        }
        if (view instanceof android.widget.SeekBar) {
            android.widget.SeekBar seek = (android.widget.SeekBar) view;
            seek.setProgressTintList(android.content.res.ColorStateList.valueOf(accent));
            seek.setProgressBackgroundTintList(android.content.res.ColorStateList.valueOf(track));
            seek.setThumbTintList(android.content.res.ColorStateList.valueOf(accent));
        }
    }

    /** 把强调色按比例压到白底上，得到 AOSP 轨道用的浅色。 */
    private static int blendOnWhite(int color, float ratio) {
        int alpha = (color >>> 24) & 0xFF;
        int r = (color >>> 16) & 0xFF;
        int g = (color >>> 8) & 0xFF;
        int b = color & 0xFF;
        int outR = Math.round(r * ratio + 255 * (1f - ratio));
        int outG = Math.round(g * ratio + 255 * (1f - ratio));
        int outB = Math.round(b * ratio + 255 * (1f - ratio));
        int outA = alpha == 0 ? 255 : alpha;
        return (outA << 24) | (outR << 16) | (outG << 8) | outB;
    }

    private void positionNestedHostView(View view, SceneDecoder.Node node, View ancestor,
                                        Map<Integer, View> wantedViews) {
        if (view == null || ancestor == null) return;
        int width = Math.max(1, node.bounds[2] - node.bounds[0]);
        int height = Math.max(1, node.bounds[3] - node.bounds[1]);
        if (view instanceof TextView && node.text != null && node.text.length() > 0
                && node.textSize > 0f) {
            int needed = (int) Math.ceil(node.textSize * 1.3f) + 2;
            if (needed > height) height = needed;
        }
        android.view.ViewGroup.LayoutParams lp = view.getLayoutParams();
        if (!(lp instanceof FrameLayout.LayoutParams)
                || lp.width != width || lp.height != height) {
            view.setLayoutParams(new FrameLayout.LayoutParams(width, height));
        }
        SceneDecoder.Node ancestorNode = null;
        for (Map.Entry<Integer, View> entry : wantedViews.entrySet()) {
            if (entry.getValue() == ancestor) {
                ancestorNode = node(entry.getKey());
                break;
            }
        }
        float[] origin = absoluteOrigin(node);
        float[] ancestorOrigin = ancestorNode == null
                ? new float[]{0f, 0f} : absoluteOrigin(ancestorNode);
        view.setX(origin[0] - ancestorOrigin[0]);
        view.setY(origin[1] - ancestorOrigin[1]);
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
                renderBands.get(bandIndex++).setNodes(nodes);
            }
        }

        List<View> orderedChildren = new ArrayList<>();
        bandIndex = 0;
        for (Object item : sequence) {
            orderedChildren.add(item instanceof List
                    ? renderBands.get(bandIndex++) : (View) item);
        }
        // 只在顺序确实变化时才重排。bringToFront 内部是 removeView + addView，
        // 每帧对 163 个子视图调用一次就是整屏重排（实测这一段的耗时 100ms+）。
        // 这里和上一帧实际下发过的顺序比对视图实例：不能用 getChildCount()
        // 比对——根容器上还挂着 accessibilityAnchor / drawerPanel / editor 等
        // 常驻子视图，数量永远对不上，判定会一直为假。
        final boolean orderChanged = !orderedChildren.equals(lastOrderedChildren);
        if (orderChanged) {
            for (View child : orderedChildren) child.bringToFront();
            lastOrderedChildren.clear();
            lastOrderedChildren.addAll(orderedChildren);
        }
        final long b4 = android.os.SystemClock.uptimeMillis();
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

    /** 坐标需随内容滚动一起平移的宿主视图（内容滚动子树的直接子视图）。 */
    private final List<View> scrollBoundHostViews = new ArrayList<>();
    private final List<Integer> scrollBoundHostNodeIds = new ArrayList<>();
    /**
     * 每个随滚动视图的祖先裁剪基准（绝对坐标，每帧由 syncHostViews 重算）。
     *
     * <p>不能拿 view.getClipBounds() 当基准再求交：那是上一轮已经收窄过的结果，
     * 反复滚动会单调收缩直到把内容整片裁掉（实测滚动几次后组件实验室内容消失）。
     */
    private final List<android.graphics.Rect> scrollBoundBaseClips = new ArrayList<>();

    private void refreshScrollBoundHostViews() {
        scrollBoundHostViews.clear();
        scrollBoundHostNodeIds.clear();
        scrollBoundBaseClips.clear();
        SceneDecoder.Node host = contentScrollNode();
        if (host == null) return;
        for (Map.Entry<Integer, View> entry : hostViewRoots.entrySet()) {
            View view = entry.getValue();
            SceneDecoder.Node node = node(entry.getKey());
            if (view == null || node == null || view.getParent() != this) continue;
            if (!insideContentScroll(node, host)) continue;
            scrollBoundHostViews.add(view);
            scrollBoundHostNodeIds.add(entry.getKey());
            scrollBoundBaseClips.add(localBaseClipOf(view));
        }
        for (Map.Entry<Integer, GuestSurfaceHostView> entry : surfaceViews.entrySet()) {
            GuestSurfaceHostView view = entry.getValue();
            SceneDecoder.Node node = node(entry.getKey());
            if (view == null || node == null || view.getParent() != this) continue;
            if (!insideContentScroll(node, host)) continue;
            scrollBoundHostViews.add(view);
            scrollBoundHostNodeIds.add(entry.getKey());
            scrollBoundBaseClips.add(localBaseClipOf(view));
        }
        for (int i = 0; i < scrollBoundHostViews.size(); i++) {
            applyContentScrollClip(scrollBoundHostViews.get(i),
                    scrollBoundHostNodeIds.get(i), scrollBoundBaseClips.get(i));
        }
    }

    /**
     * 按内容视口裁剪宿主视图（真实 View 只做平移，不会被父容器自动裁掉）。
     *
     * <p>此前宿主控件只按祖先边界裁剪，越出内容视口上沿的行仍整块绘制：滚动后
     * 行标题、副标题直接画到工具栏与副标题区之上。画布带一侧早已用
     * {@link #contentScrollClipFor} 裁过，这里把同一矩形换算成本地 clipBounds 下发。
     */
    /**
     * 视图的祖先裁剪基准（**本地坐标**，随滚动不变）。
     *
     * <p>必须存本地坐标：祖先随内容一起滚动，若存绝对坐标，滚动量一大基准就与
     * 视口错开，求交后整片被裁空（实测快速滑动后内容整块消失）。
     */
    private static android.graphics.Rect localBaseClipOf(View view) {
        android.graphics.Rect clip = view == null ? null : view.getClipBounds();
        return clip == null || clip.isEmpty() ? null : new android.graphics.Rect(clip);
    }

    private void applyContentScrollClip(View view, int nodeId,
                                      android.graphics.Rect baseClip) {
        if (view == null) return;
        // 抽屉打开态由 syncHostViews 按抽屉右边缘裁剪，避免两处互相覆盖。
        if (drawerEdgePx() > 0) return;
        SceneDecoder.Node node = node(nodeId);
        if (node == null) return;
        android.graphics.Rect viewport = contentScrollClipFor(node);
        if (viewport == null) {
            if (view.getClipBounds() != null) view.setClipBounds(null);
            return;
        }
        // 全部换算到**视图本地坐标**后再求交：视口矩形是绝对坐标，祖先裁剪基准
        // 是本地坐标，混用会让交集恒为空 —— 反复滚动几次后所有宿主文本被裁掉，
        // 界面上只剩画布带画的底色块（实证三轮上下滚动后文字全部消失）。
        android.graphics.Rect local = new android.graphics.Rect(
                Math.round(viewport.left - view.getX()),
                Math.round(viewport.top - view.getY()),
                Math.round(viewport.right - view.getX()),
                Math.round(viewport.bottom - view.getY()));
        if (baseClip != null && !baseClip.isEmpty() && !local.intersect(baseClip)) {
            local.setEmpty();
        }
        if (!local.equals(view.getClipBounds())) view.setClipBounds(local);
    }

    /**
     * 滚动量变化时把随内容滚动的宿主视图按差值平移。
     *
     * <p>宿主滚动是纯本地的：guest 界面没变就不会再来帧，而宿主控件坐标只在收到
     * 新帧的 syncHostViews 里写。此前滚动只失效画布带，于是画布带按新滚动量重绘、
     * 宿主文本停在上一帧坐标，两者纵坐标差一个滚动增量（实证同一屏里行标题盒比
     * 它所属行容器高出约 55px，相邻行的不透明底色因此压住标题）。
     */
    private void shiftScrollBoundHostViews(int delta) {
        for (int i = 0; i < scrollBoundHostViews.size(); i++) {
            View view = scrollBoundHostViews.get(i);
            if (delta != 0) view.setY(view.getY() - delta);
            applyContentScrollClip(view, scrollBoundHostNodeIds.get(i),
                    scrollBoundBaseClips.get(i));
        }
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
        // 尺寸不变时不要重设 LayoutParams：setLayoutParams 会让该控件（及其父）
        // 再走一次 requestLayout，163 个子控件每帧各来一次就是一次全屏重排，
        // 实测打开抽屉那一帧的 syncHostViews 因此要 54ms（画面明显卡一下）。
        android.view.ViewGroup.LayoutParams existing = view.getLayoutParams();
        if (!(existing instanceof FrameLayout.LayoutParams)
                || existing.width != width || existing.height != height) {
            FrameLayout.LayoutParams params =
                    new FrameLayout.LayoutParams(width, height);
            params.leftMargin = 0;
            params.topMargin = 0;
            view.setLayoutParams(params);
        }
        // 坐标直接写：setX/setY 只改平移量，不触发布局；先前的 postOnAnimation
        // 让每帧都排 163 个 Runnable 到下一帧执行，同样在拖慢开合。
        final float originX = origin[0];
        final float originY = origin[1];
        Runnable previous = pendingPositions.remove(view);
        if (previous != null) view.removeCallbacks(previous);
        if (view.getX() != originX) view.setX(originX);
        if (view.getY() != originY) view.setY(originY);
        // 宿主控件同样按祖先边界裁剪：真实 View 只做平移，不会被父容器自动裁掉。
        android.graphics.Rect ancestorClip = ancestorClipFor(node);
        if (ancestorClip != null) {
            android.graphics.Rect local = new android.graphics.Rect(
                    Math.round(ancestorClip.left - originX),
                    Math.round(ancestorClip.top - originY),
                    Math.round(ancestorClip.right - originX),
                    Math.round(ancestorClip.bottom - originY));
            if (!local.equals(view.getClipBounds())) view.setClipBounds(local);
        } else if (view.getClipBounds() != null && drawerEdgePx() <= 0) {
            view.setClipBounds(null);
        }
        view.setPivotX(0f);
        view.setPivotY(0f);
        view.setScaleX((float) Math.hypot(node.matrix[0], node.matrix[3]));
        view.setScaleY((float) Math.hypot(node.matrix[1], node.matrix[4]));
        view.setRotation((float) Math.toDegrees(Math.atan2(node.matrix[3], node.matrix[0])));
    }

    /** 内容 ScrollView 的最大滚动量（子内容高度 - 可视高度）。 */
    private int scrollContainerMax() {
        SceneDecoder.Node host = contentScrollNode();
        if (host == null) return 0;
        int contentHeight = 0;
        for (SceneDecoder.Node child : frame.nodes) {
            if (child.parentId != host.objectId) continue;
            contentHeight = Math.max(contentHeight, child.bounds[3] - child.bounds[1]);
        }
        return Math.max(0, contentHeight - (host.bounds[3] - host.bounds[1]));
    }

    /**
     * 新帧到来时把滚动量夹到当前内容的上限。
     *
     * <p>切段后可见 section 变短（例如从组件实验室切到 Basics / Lists），宿主仍
     * 记着上一段的滚动量，整页内容被滚出视口、只剩空白（直装里 ScrollView 会按
     * 新内容高度自动夹紧）。必须在 syncHostViews 之前夹：之后的定位与裁剪都按
     * 新的 sceneScrollY 重算。
     */
    private void clampSceneScroll() {
        if (frame == null) return;
        final int maxScroll = scrollContainerMax();
        if (sceneScrollY <= maxScroll) return;
        sceneScrollY = maxScroll;
    }

    /**
     * 内容 ScrollView 的可视裁剪区（视图坐标）；节点不在其子树内时返回 null。
     *
     * <p>滚动只做平移，若不裁剪，上滑的内容会画到工具栏区域之上。
     */
    public android.graphics.Rect contentScrollClipFor(SceneDecoder.Node node) {
        if (node == null) return null;
        SceneDecoder.Node host = contentScrollNode();
        if (host == null || !insideContentScroll(node, host)) return null;
        // 视口矩形固定在屏幕上：直接用宿主的绝对原点（它不再被减去滚动量），
        // 而不是"父原点 + bounds"，否则会随滚动一起上移。
        float[] hostOrigin = absoluteOrigin(host);
        float x = hostOrigin[0];
        float y = hostOrigin[1];
        return new android.graphics.Rect((int) x, (int) y,
                (int) x + (host.bounds[2] - host.bounds[0]),
                (int) y + (host.bounds[3] - host.bounds[1]));
    }

    /**
     * 祖先裁剪区（视图坐标）：AOSP ViewGroup 默认 clipChildren=true，子视图超出父边界
     * 的部分不画。此前宿主只按"内容 ScrollView 视口"裁剪，子项仍可越出父容器：
     * 实测组件实验室滚动后 RecyclerView（y=-463..197）的子行画到 y=792，直接压在
     * 下方的 ViewPager2（y=314..854）上，整页错乱。
     */
    public android.graphics.Rect ancestorClipFor(SceneDecoder.Node node) {
        if (node == null || node.parentId == 0xFFFFFFFF) return null;
        SceneDecoder.Node scrollHost = contentScrollNode();
        SceneDecoder.Node current = node(parentIdOf(node));
        android.graphics.Rect result = null;
        for (int depth = 0; current != null && depth < 128; depth++) {
            // 内容 ScrollView 自身及其以上的祖先不参与：视口是固定在屏幕上的，
            // 它与"随内容滚动的子项"之间的相对位置随滚动量变化，把它的矩形算进
            // 祖先裁剪会让基准随滚动漂移——滚动几轮后基准与视口错开，宿主文本被
            // 整片裁掉（实测滚到底再滚回顶部，卡片文字与段标题消失/只剩半截）。
            // 视口裁剪由 contentScrollClipFor 单独负责。
            if (current == scrollHost) break;
            final int w = current.bounds[2] - current.bounds[0];
            final int h = current.bounds[3] - current.bounds[1];
            if (w > 0 && h > 0) {
                float[] origin = absoluteOrigin(current);
                android.graphics.Rect r = new android.graphics.Rect(
                        (int) origin[0], (int) origin[1],
                        (int) origin[0] + w, (int) origin[1] + h);
                if (result == null) {
                    result = r;
                } else if (!result.intersect(r)) {
                    result.setEmpty();
                }
            }
            if (current.parentId == 0xFFFFFFFF) break;
            current = node(current.parentId);
        }
        return result;
    }

    private static int parentIdOf(SceneDecoder.Node node) {
        return node.parentId;
    }

    private SceneDecoder.Node cachedScrollNode;
    private SceneDecoder.Frame cachedScrollFrame;

    /** 内容 ScrollView：按帧缓存，此前每个节点每次几何计算都要全表扫一遍。 */
    private SceneDecoder.Node contentScrollNode() {
        if (frame == null) return null;
        if (cachedScrollFrame == frame) return cachedScrollNode;
        cachedScrollNode = null;
        for (SceneDecoder.Node node : frame.nodes) {
            if (node.className == null || !node.className.contains("ScrollView")) continue;
            // 排除横向滚动容器：组件实验室的芯片行是 HorizontalScrollView，同样
            // match_parent 全宽，此前会被当成"内容滚动宿主"先命中，真正的纵向
            // ScrollView 于是拿不到裁剪区 —— 滚动后内容直接画到工具栏上、行文本
            // 被裁掉只剩空白块（实测仅该页复现，其它页没有横向滚动容器）。
            if (node.className.contains("Horizontal")) continue;
            if (node.bounds[2] - node.bounds[0] >= frame.viewportWidth - 2) {
                cachedScrollNode = node;
                break;
            }
        }
        cachedScrollFrame = frame;
        return cachedScrollNode;
    }

    private boolean insideContentScroll(SceneDecoder.Node node, SceneDecoder.Node host) {
        SceneDecoder.Node current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.objectId == host.objectId) return true;
            if (current.parentId == 0xFFFFFFFF) return false;
            current = node(current.parentId);
        }
        return false;
    }

    public float[] absoluteOrigin(SceneDecoder.Node node) {
        float x = 0f;
        float y = 0f;
        // 直接用已维护好的 nodesById：此前这里每次都新建 HashMap 并把整帧节点
        // 全量 put 一遍，而它每帧要为每个节点调用——232 节点 × 每帧多次调用，
        // 打开抽屉时整屏几何重算会明显卡一下（与动画无关）。
        SceneDecoder.Node current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            x += current.bounds[0];
            y += current.bounds[1];
            if (current.parentId == 0xFFFFFFFF) break;
            current = nodesById.get(current.parentId);
        }
        SceneDecoder.Node scrollHost = contentScrollNode();
        // 滚动宿主自己是视口，不随内容滚动：把它也算进"子树内"会让视口连同裁剪
        // 一起上移，裁剪顶压进视口里，落在裁剪顶之上的文本被整片切掉
        // （实证反复滚动后上半屏文字全部消失、只剩底色块）。
        if (scrollHost != null && sceneScrollY != 0 && node != scrollHost
                && insideContentScroll(node, scrollHost)) {
            y -= sceneScrollY;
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
