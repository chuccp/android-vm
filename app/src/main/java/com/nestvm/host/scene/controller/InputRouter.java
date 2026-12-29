package com.nestvm.host.scene.controller;

import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Matrix;
import android.view.MotionEvent;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.scene.adapter.HostViewBinder;
import com.nestvm.host.scene.diagnostics.SceneDiagnostics;
import com.nestvm.host.scene.geometry.SceneGeometry;
import com.nestvm.host.scene.geometry.SceneHitTester;
import com.nestvm.host.scene.model.SceneLayer;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;

import java.util.List;

/**
 * The single input entry for touch, gestures, buttons, wheel and semantic
 * widget events. No adapter, overlay or host view owns a bypass state machine.
 */
public final class InputRouter {
    public static final int OWNER_NONE = 0;
    public static final int OWNER_MODAL = 1;
    public static final int OWNER_PLUGIN = 2;
    public static final int OWNER_EDITOR = 3;
    public static final int OWNER_HOST_WIDGET = 4;
    public static final int OWNER_VIEWPORT = 5;
    public static final int OWNER_GUEST = 6;

    /** 输入/IME 调试日志开关：setprop log.tag.NestVmImeDbg DEBUG 打开，默认关闭。 */
    private static final boolean IME_DBG =
            android.util.Log.isLoggable("NestVmImeDbg", android.util.Log.DEBUG);
    private static final int OVERSCROLL_SLOT_FAST = 1;
    private static final int OVERSCROLL_SLOT_SLOW = 2;

    private final View host;
    private final SceneStore store;
    private final SceneGeometry geometry;
    private final SceneHitTester hitTester;
    private final OverlayController overlay;
    private final ViewportController viewport;
    private final EditorController editor;
    private final SurfaceController surfaces;
    private final HostViewBinder hostViews;
    private final SceneDiagnostics diagnostics;
    private final PressFeedbackHost pressFeedback;
    private int pressedMaterialHostObjectId;

    private View activePlugin;
    private int pressedLongObjectId;
    private int pressedHostClickObjectId;
    private int pressedNavObjectId;
    private float downX;
    private float downY;
    private float lastMoveY;
    private float lastMoveX;
    private boolean scrollHorizontal;
    private boolean longPressFired;
    private boolean scrollGestureConsumed;
    private VelocityTracker velocityTracker;
    private SceneNode scrollTarget;
    private boolean modalGesture;
    private boolean modalRawGuest;
    private boolean overlayOutsideGesture;
    private int gestureHitObjectId;
    private boolean rawTouchCancelled;
    private boolean rawTouchSuppressed;
    private boolean rawGuestGesture;
    /** 已排队的 overscroll 抓取槽位（见 scheduleOverscrollCapture）。 */
    private int overscrollSlotsScheduled;
    private boolean drawerScrimTap;
    private final DrawerController drawers;
    private final int drawerEdgePx;
    private boolean drawerDragCandidate;
    private boolean drawerDragConsumed;
    private boolean drawerDragOpening;
    private float drawerDragStartProgress;
    private float drawerDragLastX;
    private long drawerDragLastTime;
    private float drawerDragVelocity;
    private int drawerDragWidth = 1;
    private int hostRangeObjectId;
    private boolean hostRangeIsRating;
    private int hostRangeLastProgress = Integer.MIN_VALUE;
    private int hostRangeLastMilliRating = Integer.MIN_VALUE;
    private int hostPickerObjectId;
    private int gestureId;
    private int sequenceId;
    private long downTime;
    private int candidateOwner = OWNER_NONE;
    private int activeOwner = OWNER_NONE;

    private final Runnable longPress;

    public InputRouter(View host, SceneStore store, SceneGeometry geometry,
                       SceneHitTester hitTester, OverlayController overlay,
                       ViewportController viewport, EditorController editor,
                       SurfaceController surfaces, HostViewBinder hostViews,
                       SceneDiagnostics diagnostics, DrawerController drawers) {
        this.host = host;
        this.store = store;
        this.geometry = geometry;
        this.hitTester = hitTester;
        this.overlay = overlay;
        this.viewport = viewport;
        this.editor = editor;
        this.surfaces = surfaces;
        this.hostViews = hostViews;
        this.diagnostics = diagnostics;
        this.drawers = drawers;
        this.drawerEdgePx = Math.max(24, Math.round(
                20f * host.getResources().getDisplayMetrics().density));
        this.pressFeedback = host instanceof PressFeedbackHost
                ? (PressFeedbackHost) host : null;
        this.longPress = () -> {
            if (pressedLongObjectId != 0 && !longPressFired) {
                longPressFired = true;
                semanticLongClick(pressedLongObjectId);
            }
        };
    }

    public int candidateOwner() {
        return candidateOwner;
    }

    public int activeOwner() {
        return activeOwner;
    }

    public void release() {
        host.removeCallbacks(longPress);
        pressedLongObjectId = 0;
        pressedHostClickObjectId = 0;
        pressedNavObjectId = 0;
        activePlugin = null;
        if (velocityTracker != null) {
            velocityTracker.recycle();
            velocityTracker = null;
        }
        scrollTarget = null;
        rawTouchCancelled = false;
        rawTouchSuppressed = false;
        rawGuestGesture = false;
        modalRawGuest = false;
        drawerScrimTap = false;
        drawerDragCandidate = false;
        drawerDragConsumed = false;
        drawerDragOpening = false;
        overlayOutsideGesture = false;
        hostRangeObjectId = 0;
        hostRangeIsRating = false;
        hostRangeLastProgress = Integer.MIN_VALUE;
        hostRangeLastMilliRating = Integer.MIN_VALUE;
        hostPickerObjectId = 0;
        activeOwner = OWNER_NONE;
        candidateOwner = OWNER_NONE;
    }

    public String semanticClick(int objectId) {
        if (blockedByFocusScope(objectId)) {
            return "blocked objectId=" + objectId + " focus-scope";
        }
        long start = System.nanoTime();
        String status = NativeBridge.nativeDispatchViewObjectClick(objectId);
        if (IME_DBG) {
            android.util.Log.i("NestVmImeDbg", "semanticClick id=" + objectId + " -> " + status);
        }
        hostViews.dispatchInput(objectId, new SceneRoutedEvent(
                SceneRoutedEvent.TYPE_CLICK, objectId, 0f, 0f, 0, ""));
        diagnostics.recordInputToGuest(System.nanoTime() - start);
        return status;
    }

    public String semanticLongClick(int objectId) {
        if (blockedByFocusScope(objectId)) {
            return "blocked objectId=" + objectId + " focus-scope";
        }
        long start = System.nanoTime();
        String status = NativeBridge.nativeDispatchViewLongClick(objectId);
        hostViews.dispatchInput(objectId, new SceneRoutedEvent(
                SceneRoutedEvent.TYPE_LONG_CLICK, objectId, 0f, 0f, 0, ""));
        diagnostics.recordInputToGuest(System.nanoTime() - start);
        return status;
    }

    public String semanticFocus(int objectId, boolean focused) {
        if (focused && blockedByFocusScope(objectId)) {
            return "blocked objectId=" + objectId + " focus-scope";
        }
        long start = System.nanoTime();
        String status = NativeBridge.nativeDispatchViewFocus(objectId, focused);
        hostViews.dispatchInput(objectId, new SceneRoutedEvent(
                SceneRoutedEvent.TYPE_FOCUS, objectId, 0f, 0f,
                focused ? 1 : 0, ""));
        diagnostics.recordInputToGuest(System.nanoTime() - start);
        return status;
    }

    public String semanticText(int objectId, String text) {
        if (blockedByFocusScope(objectId)) {
            return "blocked objectId=" + objectId + " focus-scope";
        }
        long start = System.nanoTime();
        String status = NativeBridge.nativeDispatchViewText(objectId, text);
        hostViews.dispatchInput(objectId, new SceneRoutedEvent(
                SceneRoutedEvent.TYPE_TEXT, objectId, 0f, 0f, 0, text));
        diagnostics.recordInputToGuest(System.nanoTime() - start);
        return status;
    }

    public String semanticSeek(int objectId, int progress, int phase) {
        if (blockedByFocusScope(objectId)) {
            return "blocked objectId=" + objectId + " focus-scope";
        }
        long start = System.nanoTime();
        String status = NativeBridge.nativeDispatchViewSeek(objectId, progress, phase);
        hostViews.dispatchInput(objectId, new SceneRoutedEvent(
                SceneRoutedEvent.TYPE_RANGE, objectId, 0f, 0f, progress, ""));
        diagnostics.recordInputToGuest(System.nanoTime() - start);
        return status;
    }

    public String semanticRating(int objectId, int milliRating) {
        if (blockedByFocusScope(objectId)) {
            return "blocked objectId=" + objectId + " focus-scope";
        }
        long start = System.nanoTime();
        String status = NativeBridge.nativeDispatchViewRating(objectId, milliRating);
        hostViews.dispatchInput(objectId, new SceneRoutedEvent(
                SceneRoutedEvent.TYPE_RANGE, objectId, 0f, 0f, milliRating, ""));
        diagnostics.recordInputToGuest(System.nanoTime() - start);
        return status;
    }

    public boolean onInterceptTouchEvent(MotionEvent event) {
        if (event == null) return true;
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            android.util.Log.i("NestVmInputRoute", "intercept-down xy=" + event.getX() + "," + event.getY()
                    + " frame=" + (store.frame() != null) + " overlay=" + (overlay.activeOverlayLayer() != null)
                    + " activePlugin=" + activePlugin);
        }
        if (activePlugin != null) {
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                activePlugin = null;
            }
            return false;
        }
        if (action == MotionEvent.ACTION_DOWN) {
            SceneNode hit = hitTester.hitTest(event.getX(), event.getY());
            if (hit != null) {
                android.util.Log.i("NestVmInputRoute", "intercept-hit id=" + hit.objectId + " cls=" + hit.className
                        + " rp=" + hit.renderPath + " plugin=" + hit.isPluginPath()
                        + " hct=" + surfaces.hostConsumesTouch(hit) + " role=" + hit.semanticRole);
            } else {
                android.util.Log.i("NestVmInputRoute", "intercept-hit null");
            }
            if (hit != null && hit.isPluginPath()
                    && surfaces.hostConsumesTouch(hit)) {
                View plugin = surfaces.viewFor(hit.objectId);
                if (plugin != null) {
                    activePlugin = plugin;
                    return false;
                }
            }
        }
        if (editor.isVisibleAt(event.getX(), event.getY())) {
            android.util.Log.i("NestVmInputRoute", "intercept-editor-visible");
            return false;
        }
        return true;
    }

    /**
     * @return true when the gesture was handled by the modal input state
     * machine; false tells SceneView to continue with super.dispatch.
     */
    public boolean dispatchTouchEvent(MotionEvent event) {
        if (store.frame() == null || event == null) return false;
        int action = event.getActionMasked();
        if (action != MotionEvent.ACTION_DOWN
                && gestureHitObjectId != 0 && !rawTouchCancelled
                && !rawGuestGesture
                && store.node(gestureHitObjectId) == null) {
            rawTouchCancelled = true;
            pressedHostClickObjectId = 0;
            pressedLongObjectId = 0;
            scrollTarget = null;
            host.removeCallbacks(longPress);
            if (hostRangeObjectId != 0) {
                finishHostRangeGesture();
            }
            if (rawGuestGesture) {
                dispatchRawTouchCancel(event);
            }
            if (pressFeedback != null) pressFeedback.endPressRipple();
            clearHostPressed();
        }
        if (action == MotionEvent.ACTION_DOWN) {
            modalGesture = false;
            overlayOutsideGesture = false;
            clearHostPressed();
            SceneLayer overlayLayer = overlay.activeOverlayLayer();
            float[] card = overlay.dialogCardRectForLayer(overlayLayer);
            boolean insideCard = card != null
                    && event.getX() >= card[0] && event.getX() <= card[2]
                    && event.getY() >= card[1] && event.getY() <= card[3];
            // 只有当弹层确实有可命中区域（root 节点可见且有非空 bounds）时，
            // 外部点才属于弹层。空壳/零尺寸 PopupWindow（root 节点缺失或
            // bounds 退化）不应吞掉整个窗口的触摸。
            if (overlayLayer != null && card != null && !insideCard
                    && overlayLayer.outsideTapPolicy
                    != SceneSemantics.TAP_POLICY_PASS_THROUGH) {
                // 弹层外点属于弹层本身，不再向下层节点派发。DISMISS 策略
                // 经 overlay token 回灌（PopupWindow 关闭 / 可取消 Dialog 的
                // cancel）；NONE 策略只吞掉触摸，阻止穿透。
                overlayOutsideGesture = true;
                gestureHitObjectId = 0;
                pressedHostClickObjectId = 0;
                pressedLongObjectId = 0;
                pressedNavObjectId = 0;
                scrollTarget = null;
                rawTouchCancelled = false;
                rawTouchSuppressed = false;
                rawGuestGesture = false;
                drawerScrimTap = false;
                host.removeCallbacks(longPress);
                if (overlayLayer.outsideTapPolicy
                        == SceneSemantics.TAP_POLICY_DISMISS) {
                    SceneNode root = store.node(overlayLayer.rootId);
                    int token = root == null ? 0 : root.overlayToken();
                    if (token != 0) {
                        long start = System.nanoTime();
                        NativeBridge.nativeDispatchPopupEvent(token, 1, 0);
                        diagnostics.recordInputToGuest(System.nanoTime() - start);
                    } else {
                        diagnostics.recordProtocolError(
                                "popup outside tap without token");
                    }
                }
                return true;
            }
            if (insideCard) {
                modalGesture = true;
            }
        }
        if (overlayOutsideGesture) {
            if (action == MotionEvent.ACTION_UP
                    || action == MotionEvent.ACTION_CANCEL) {
                overlayOutsideGesture = false;
            }
            return true;
        }
        if (modalGesture) {
            boolean handled = onTouchEvent(event);
            if (action == MotionEvent.ACTION_UP
                    || action == MotionEvent.ACTION_CANCEL) {
                modalGesture = false;
            }
            return handled;
        }
        return false;
    }

    private void pressHostView(SceneNode hit) {
        clearHostPressed();
        if (hit == null
                || hit.renderPath != SceneSemantics.RENDER_PATH_HOST_VIEW
                || !hit.isClickable()
                || (hit.flags & SceneSemantics.FLAG_ENABLED) == 0) {
            return;
        }
        View view = hostViews.viewFor(hit.objectId);
        if (view == null || !view.isClickable() || !view.isEnabled()) return;
        view.setPressed(true);
        pressedMaterialHostObjectId = hit.objectId;
    }

    private void clearHostPressed() {
        if (pressedMaterialHostObjectId == 0) return;
        View view = hostViews.viewFor(pressedMaterialHostObjectId);
        if (view != null) view.setPressed(false);
        pressedMaterialHostObjectId = 0;
    }

    public boolean onTouchEvent(MotionEvent event) {
        if (event != null) android.util.Log.i("NestVmInputRoute", "onTouch action=" + event.getActionMasked() + " frame=" + (store.frame() != null));
        if (store.frame() == null || event == null) return false;
        int action = event.getActionMasked();
        boolean drawerPointerGesture = false;
        if (action == MotionEvent.ACTION_DOWN) {
            clearHostPressed();
        }
        if ((action == MotionEvent.ACTION_UP
                || action == MotionEvent.ACTION_CANCEL) && pressFeedback != null) {
            pressFeedback.endPressRipple();
        }
        if (action == MotionEvent.ACTION_UP
                || action == MotionEvent.ACTION_CANCEL) {
            clearHostPressed();
        }
        if (hostPickerObjectId != 0) {
            dispatchHostPickerTouch(event);
            if (action == MotionEvent.ACTION_UP
                    || action == MotionEvent.ACTION_CANCEL) {
                hostPickerObjectId = 0;
                activeOwner = OWNER_NONE;
                candidateOwner = OWNER_NONE;
                rawTouchSuppressed = false;
                scrollTarget = null;
                gestureHitObjectId = 0;
            }
            return true;
        }
        if (action == MotionEvent.ACTION_MOVE) {
            float dx = event.getX() - downX;
            float dy = event.getY() - downY;
            int slop = ViewConfiguration.get(host.getContext()).getScaledTouchSlop();
            if (drawerDragCandidate && !drawerDragConsumed && drawers != null) {
                boolean horizontal = Math.abs(dx) > slop
                        && Math.abs(dx) > Math.abs(dy);
                boolean directionOk = drawerDragOpening ? dx > 0f : dx < 0f;
                if (horizontal && directionOk) {
                    drawerDragConsumed = true;
                    drawerDragCandidate = false;
                    drawerDragStartProgress = drawers.beginDrag(drawerDragOpening);
                    SceneNode surface = overlay.drawerSurfaceNode();
                    if (surface != null && geometry.width(surface) > 0) {
                        drawerDragWidth = geometry.width(surface);
                    }
                    if (drawerDragWidth <= 0) {
                        drawerDragWidth = Math.max(1, host.getWidth());
                    }
                    pressedHostClickObjectId = 0;
                    pressedNavObjectId = 0;
                    pressedLongObjectId = 0;
                    host.removeCallbacks(longPress);
                    if (hostRangeObjectId != 0) finishHostRangeGesture();
                    if (rawGuestGesture) {
                        dispatchRawTouchCancel(event);
                        rawGuestGesture = false;
                        rawTouchCancelled = true;
                    }
                    rawTouchSuppressed = true;
                    if (pressFeedback != null) pressFeedback.endPressRipple();
                    clearHostPressed();
                    // Do not preserve the pre-slop jump: start tracking from
                    // the current pointer position (matches ViewDragHelper).
                    drawerDragLastX = event.getX();
                    drawerDragLastTime = event.getEventTime();
                    drawerDragVelocity = 0f;
                    activeOwner = OWNER_MODAL;
                    SceneNode liveSurface = overlay.drawerSurfaceNode();
                    if (liveSurface != null && geometry.width(liveSurface) > 0) {
                        drawerDragWidth = geometry.width(liveSurface);
                    }
                    drawers.dragTo(drawerDragStartProgress
                            + dx / Math.max(1, drawerDragWidth));
                } else if (Math.abs(dy) > slop && Math.abs(dy) > Math.abs(dx)) {
                    // Vertical movement wins: leave the edge gesture alone and
                    // let content scrolling proceed normally.
                    drawerDragCandidate = false;
                }
            }
            if (drawerDragConsumed) {
                long moveDt = event.getEventTime() - drawerDragLastTime;
                float moveDx = event.getX() - drawerDragLastX;
                if (moveDt > 0 && drawerDragLastTime > 0) {
                    float instant = moveDx * 1000f / moveDt;
                    drawerDragVelocity = drawerDragVelocity * 0.4f + instant * 0.6f;
                }
                drawerDragLastX = event.getX();
                drawerDragLastTime = event.getEventTime();
                SceneNode liveSurface = overlay.drawerSurfaceNode();
                if (liveSurface != null && geometry.width(liveSurface) > 0) {
                    drawerDragWidth = geometry.width(liveSurface);
                }
                drawers.dragTo(drawerDragStartProgress
                        + dx / Math.max(1, drawerDragWidth));
                lastMoveY = event.getY();
                if (velocityTracker != null) velocityTracker.addMovement(event);
                if (dx * dx + dy * dy > slop * slop) {
                    host.removeCallbacks(longPress);
                    pressedLongObjectId = 0;
                }
            } else {
                boolean scrollAllowed = overlay.openDrawerNode() == null
                        || (scrollTarget != null
                        && overlay.isInsideDrawer(scrollTarget));
                if (scrollAllowed && scrollTarget != null) {
                    SceneNode target = store.node(scrollTarget.objectId);
                    if (target != null) {
                        boolean vertical = Math.abs(dy) > Math.abs(dx);
                        if (!scrollGestureConsumed) {
                            // 原始触摸已下发给 guest 时不要抢滚动：宿主一侧的
                            // cancel + dragScrollBy 只做视口偏移，既不会驱动
                            // guest 的 NestedScrollView/RecyclerView 嵌套滚动，也
                            // 无法触发下拉刷新、上拉加载更多、边缘 overscroll 与
                            // 原生 fling。把这些手势完整交给 guest 处理。
                            final boolean guestOwnedTouch =
                                    rawGuestGesture && !rawTouchCancelled;
                            boolean armVertical = vertical && Math.abs(dy) > slop
                                    && target.scrollRange[1] > 0
                                    && !guestOwnedTouch;
                            boolean armHorizontal = !vertical && Math.abs(dx) > slop
                                    && target.scrollRange[0] > 0
                                    && !guestOwnedTouch;
                            if (armVertical || armHorizontal) {
                                // Arm on the slop-crossing frame: raw touch is
                                // cancelled and host-owned scroll starts from
                                // the current pointer position with no jump.
                                scrollGestureConsumed = true;
                                scrollHorizontal = armHorizontal;
                                activeOwner = OWNER_VIEWPORT;
                                pressedHostClickObjectId = 0;
                                pressedLongObjectId = 0;
                                host.removeCallbacks(longPress);
                                if (hostRangeObjectId != 0) {
                                    finishHostRangeGesture();
                                }
                                if (rawGuestGesture) {
                                    dispatchRawTouchCancel(event);
                                    rawGuestGesture = false;
                                    rawTouchCancelled = true;
                                }
                                rawTouchSuppressed = true;
                                if (pressFeedback != null) {
                                    pressFeedback.endPressRipple();
                                }
                                clearHostPressed();
                                lastMoveX = event.getX();
                                lastMoveY = event.getY();
                            }
                        } else {
                            int delta = scrollHorizontal
                                    ? Math.round(lastMoveX - event.getX())
                                    : Math.round(lastMoveY - event.getY());
                            if (delta != 0) {
                                viewport.dragScrollBy(target.objectId,
                                        scrollHorizontal ? delta : 0,
                                        scrollHorizontal ? 0 : delta);
                                activeOwner = OWNER_VIEWPORT;
                            }
                            lastMoveX = event.getX();
                            lastMoveY = event.getY();
                        }
                    }
                }
                if (hostRangeObjectId != 0 && !scrollGestureConsumed) {
                    SceneNode rangeNode = store.node(hostRangeObjectId);
                    if (rangeNode == null) {
                        finishHostRangeGesture();
                    } else {
                        updateHostRangeGesture(rangeNode, event.getX());
                    }
                }
                lastMoveY = event.getY();
                if (velocityTracker != null) velocityTracker.addMovement(event);
                if (dx * dx + dy * dy > slop * slop) {
                    host.removeCallbacks(longPress);
                    pressedLongObjectId = 0;
                }
            }
        }
        if (action == MotionEvent.ACTION_DOWN) {
            downX = event.getX();
            downY = event.getY();
            lastMoveX = downX;
            lastMoveY = downY;
            gestureId++;
            sequenceId++;
            downTime = event.getDownTime();
            candidateOwner = OWNER_NONE;
            activeOwner = OWNER_NONE;
            scrollGestureConsumed = false;
            scrollHorizontal = false;
            scrollTarget = null;
            gestureHitObjectId = 0;
            rawTouchCancelled = false;
            viewport.stopFling();
            host.removeCallbacks(longPress);
            if (velocityTracker == null) {
                velocityTracker = VelocityTracker.obtain();
            } else {
                velocityTracker.clear();
            }
            velocityTracker.addMovement(event);
            longPressFired = false;
            pressedLongObjectId = 0;
            pressedHostClickObjectId = 0;
            pressedNavObjectId = 0;
            rawTouchSuppressed = false;
            rawGuestGesture = false;
            modalRawGuest = false;
            drawerScrimTap = false;
            drawerDragCandidate = false;
            drawerDragConsumed = false;
            drawerDragOpening = false;
            drawerDragVelocity = 0f;
            hostRangeObjectId = 0;
            hostRangeIsRating = false;
            hostRangeLastProgress = Integer.MIN_VALUE;
            hostRangeLastMilliRating = Integer.MIN_VALUE;
            hostPickerObjectId = 0;
            SceneLayer overlayLayer = overlay.activeDialogLayer();
            int focusLayerId = overlay.focusLayerId(overlayLayer);
            SceneNode openDrawer = overlay.openDrawerNode();
            if (openDrawer != null && overlayLayer == null) {
                SceneNode topHit = hitTester.hitTest(event.getX(), event.getY());
                if (topHit == null || !geometry.isInside(topHit, openDrawer)) {
                    drawerScrimTap = true;
                    rawTouchSuppressed = true;
                    candidateOwner = OWNER_MODAL;
                    activeOwner = candidateOwner;
                }
            }
            if (drawers != null && overlayLayer == null
                    && !editor.isVisibleAt(event.getX(), event.getY())) {
                if (openDrawer != null) {
                    boolean insideDrawer = geometry.containsPoint(
                            openDrawer, event.getX(), event.getY());
                    if (insideDrawer || drawerScrimTap) {
                        drawerDragCandidate = true;
                        drawerDragOpening = false;
                        drawerDragStartProgress = drawers.currentProgress();
                        drawerDragWidth = drawerWidth();
                        drawerDragLastX = event.getX();
                        drawerDragLastTime = event.getEventTime();
                    }
                } else if (event.getX() <= drawerEdgePx) {
                    drawerDragCandidate = true;
                    drawerDragOpening = true;
                    drawerDragStartProgress = drawers.currentProgress();
                    drawerDragWidth = drawerWidth();
                    drawerDragLastX = event.getX();
                    drawerDragLastTime = event.getEventTime();
                }
            }
            List<SceneLayer> layers = store.index().layers();
            if (!drawerScrimTap) {
                for (int i = layers.size() - 1; i >= 0; i--) {
                    SceneLayer layer = layers.get(i);
                    if (overlayLayer != null && layer.layerId != focusLayerId) {
                        continue;
                    }
                    SceneNode hit = hitTester.hitTestInLayer(layer,
                            event.getX(), event.getY());
                    if (hit == null) continue;
                    if (pressFeedback != null) {
                        pressFeedback.startPressRipple(
                                hit, event.getX(), event.getY());
                    }
                    pressHostView(hit);
                    gestureHitObjectId = hit.objectId;
                    android.util.Log.i("NestVmInputRoute", "hit id=" + hit.objectId + " cls=" + hit.className
                            + " rp=" + hit.renderPath + " click=" + hit.isClickable() + " flags=" + hit.flags
                            + " role=" + hit.semanticRole + " bounds=" + java.util.Arrays.toString(hit.bounds)
                            + " modal=" + modalGesture + " layer=" + hit.layerId);
                    if (IME_DBG) {
                        android.util.Log.i("NestVmImeDbg", "down xy=" + event.getX() + "," + event.getY()
                                + " hit=" + hit.objectId + " cls=" + hit.className
                                + " role=" + hit.semanticRole + " rp=" + hit.renderPath
                                + " flags=" + hit.flags + " bounds="
                                + java.util.Arrays.toString(hit.bounds)
                                + " parent=" + hit.parentId + " layer=" + hit.layerId
                                + " layers=" + store.index().layers().size()
                                + " activeLayer=" + (overlay.activeOverlayLayer() == null ? -1 : overlay.activeOverlayLayer().layerId)
                                + " children=" + hitChildrenSummary(hit));
                    }
                    final boolean insideDrawer = openDrawer != null
                            && overlayLayer == null
                            && geometry.isInside(hit, openDrawer);
                    final boolean editable = hit.isEditable()
                            && (hit.flags & SceneSemantics.FLAG_ENABLED) != 0;
                    final boolean hostEditable = isHostEditable(hit);
                    final boolean hostClick = isHostSemanticClick(hit);
                    final boolean hostRange = isHostSeekOrRating(hit);
                    final boolean hostPicker = isHostPicker(hit);
                    final boolean modalClickable = hit.isClickable()
                            && (hit.flags & SceneSemantics.FLAG_ENABLED) != 0
                            && modalGesture && hit.layerId == focusLayerId;
                    final boolean drawerClickable = insideDrawer && hit.isClickable()
                            && (hit.flags & SceneSemantics.FLAG_ENABLED) != 0;
                    if (hostClick || modalClickable || drawerClickable) {
                        pressedHostClickObjectId = hit.objectId;
                    }
                    if (insideDrawer || hostClick || hostEditable || hostRange
                            || hostPicker) {
                        rawTouchSuppressed = true;
                    }
                    if (hit.navIcon) {
                        final int navHeight = hit.bounds[3] - hit.bounds[1];
                        float[] navOrigin = geometry.absoluteOrigin(hit);
                        if (navHeight > 0
                                && event.getX() >= navOrigin[0]
                                && event.getX() <= navOrigin[0] + navHeight
                                && event.getY() >= navOrigin[1]
                                && event.getY() <= navOrigin[1] + navHeight) {
                            pressedNavObjectId = hit.objectId;
                            pressedHostClickObjectId = 0;
                            rawTouchSuppressed = true;
                        }
                    }
                    if (editable) {
                        if (IME_DBG) {
                            android.util.Log.i("NestVmImeDbg", "hit editable id=" + hit.objectId
                                    + " cls=" + hit.className + " flags=" + hit.flags
                                    + " focused=" + ((hit.flags & SceneSemantics.FLAG_FOCUSED) != 0));
                        }
                        String fs = semanticFocus(hit.objectId, true);
                        if (IME_DBG) {
                            android.util.Log.i("NestVmImeDbg", "semanticFocus=" + fs);
                        }
                        editor.focus(hit);
                    } else if (IME_DBG && hit != null && hit.className != null
                            && hit.className.contains("Edit")) {
                        android.util.Log.i("NestVmImeDbg", "hit non-editable id=" + hit.objectId
                                + " cls=" + hit.className + " flags=" + hit.flags);
                    }
                    if (hostRange) {
                        beginHostRangeGesture(hit, event);
                    }
                    if (hostPicker) {
                        hostPickerObjectId = hit.objectId;
                    }
                    if (hostClick && hit.isFocusable()) {
                        semanticFocus(hit.objectId, true);
                    }
                    if (!editable && !hostPicker && hit.isLongClickable()
                            && (modalGesture || insideDrawer || hostClick)) {
                        pressedLongObjectId = hit.objectId;
                        host.postDelayed(longPress,
                                ViewConfiguration.getLongPressTimeout());
                    }
                    if (hostPicker) {
                        candidateOwner = OWNER_HOST_WIDGET;
                    } else if (modalGesture) {
                        candidateOwner = OWNER_MODAL;
                    } else if (pressedNavObjectId != 0) {
                        candidateOwner = OWNER_VIEWPORT;
                    } else if (editable) {
                        candidateOwner = OWNER_EDITOR;
                    } else if (insideDrawer) {
                        candidateOwner = OWNER_VIEWPORT;
                    } else if (hostClick || hostRange) {
                        candidateOwner = OWNER_HOST_WIDGET;
                    } else if (hit.isPluginPath()) {
                        candidateOwner = OWNER_PLUGIN;
                    } else {
                        candidateOwner = OWNER_GUEST;
                    }
                    activeOwner = candidateOwner;
                    scrollTarget = geometry.nearestScrollableAncestor(hit, true);
                    if (scrollTarget != null
                            && scrollTarget.viewportOwner
                            == SceneSemantics.VIEWPORT_OWNER_HOST_PLUGIN) {
                        // Surface/WebView plugin content keeps its own scroll
                        // state and receives the gesture through its own view.
                        scrollTarget = null;
                    }
                    break;
                }
            }
            if (hostPickerObjectId != 0) {
                host.removeCallbacks(longPress);
                dispatchHostPickerTouch(event);
                if (velocityTracker != null) {
                    velocityTracker.recycle();
                    velocityTracker = null;
                }
                return true;
            }
            // 模态弹层内命中的是普通 guest 内容（Compose/自定义绘制，无宿主可消费的
// 语义控件）时，原始触摸仍必须下发给 guest，由 guest 自己做命中测试。
            modalRawGuest = modalGesture && !rawTouchSuppressed && pressedHostClickObjectId == 0;
            rawGuestGesture =
                    !rawTouchSuppressed && (!modalGesture || modalRawGuest) && !drawerScrimTap;
        } else if (action == MotionEvent.ACTION_UP
                || action == MotionEvent.ACTION_CANCEL) {
            host.removeCallbacks(longPress);
            pressedLongObjectId = 0;
            final int finishedScrollNode =
                    scrollGestureConsumed && scrollTarget != null
                            ? scrollTarget.objectId : 0;
            if (drawerDragConsumed && drawers != null) {
                drawerPointerGesture = true;
                float progress = drawers.currentProgress();
                float velocity = drawerDragVelocity;
                boolean targetOpen;
                if (velocity > 400f) {
                    targetOpen = true;
                } else if (velocity < -400f) {
                    targetOpen = false;
                } else {
                    targetOpen = progress >= 0.5f;
                }
                drawers.settle(targetOpen, velocity);
                activeOwner = OWNER_NONE;
                candidateOwner = OWNER_NONE;
            }
            drawerDragConsumed = false;
            drawerDragCandidate = false;
            if (velocityTracker != null) {
                velocityTracker.addMovement(event);
                velocityTracker.computeCurrentVelocity(1000);
                final float vx = velocityTracker.getXVelocity();
                final float vy = velocityTracker.getYVelocity();
                velocityTracker.recycle();
                velocityTracker = null;
                if (finishedScrollNode != 0) {
                    viewport.finishDrag(finishedScrollNode,
                            action == MotionEvent.ACTION_UP ? vx : 0f,
                            action == MotionEvent.ACTION_UP ? vy : 0f);
                }
            } else if (finishedScrollNode != 0) {
                viewport.finishDrag(finishedScrollNode, 0f, 0f);
            }
            if (hostRangeObjectId != 0) {
                finishHostRangeGesture();
            }
        }
        if (action == MotionEvent.ACTION_UP && pressedNavObjectId != 0) {
            final float navDx = event.getX() - downX;
            final float navDy = event.getY() - downY;
            final int navSlop = ViewConfiguration.get(host.getContext())
                    .getScaledTouchSlop();
            if (!drawerPointerGesture
                    && navDx * navDx + navDy * navDy <= navSlop * navSlop) {
                if (drawers != null) {
                    drawers.animateTo(true, 0f);
                } else {
                    final int drawerId = overlay.drawerObjectId();
                    if (drawerId != 0) {
                        NativeBridge.nativeDispatchViewDrawer(drawerId, true);
                    }
                }
            }
            pressedNavObjectId = 0;
        }
        if (action == MotionEvent.ACTION_CANCEL) pressedNavObjectId = 0;
        if (IME_DBG && (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL)) {
            android.util.Log.i("NestVmImeDbg", "up action=" + action + " scroll="
                    + scrollGestureConsumed + " cancelled=" + rawTouchCancelled
                    + " suppressed=" + rawTouchSuppressed + " rawGuest=" + rawGuestGesture);
        }
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_UP) {
            android.util.Log.i("NestVmInputRoute", "end-down action=" + action + " consumed=" + scrollGestureConsumed
                    + " cancelled=" + rawTouchCancelled + " suppressed=" + rawTouchSuppressed
                    + " rawGuest=" + rawGuestGesture + " owner=" + activeOwner + " target=" + (scrollTarget != null));
        }
        if (!scrollGestureConsumed && !rawTouchCancelled
                && !rawTouchSuppressed) {
            dispatchRawTouch(event);
        }
        if (action == MotionEvent.ACTION_UP && drawerScrimTap
                && !drawerPointerGesture) {
            int slop = ViewConfiguration.get(host.getContext()).getScaledTouchSlop();
            float dx = event.getX() - downX;
            float dy = event.getY() - downY;
            if (dx * dx + dy * dy <= slop * slop) {
                if (drawers != null) {
                    drawers.animateTo(false, 0f);
                } else {
                    final int drawerId = overlay.drawerObjectId();
                    if (drawerId != 0) {
                        NativeBridge.nativeDispatchViewDrawer(drawerId, false);
                    }
                }
            }
        }
        if (action == MotionEvent.ACTION_UP && !longPressFired
                && !drawerPointerGesture && pressedHostClickObjectId != 0) {
            int slop = ViewConfiguration.get(host.getContext()).getScaledTouchSlop();
            float dx = event.getX() - downX;
            float dy = event.getY() - downY;
            if (dx * dx + dy * dy <= slop * slop) {
                semanticClick(pressedHostClickObjectId);
                if (overlay.openDrawerNode() != null) {
                    if (drawers != null) {
                        drawers.animateTo(false, 0f);
                    } else {
                        final int openDrawerId = overlay.drawerObjectId();
                        if (openDrawerId != 0) {
                            NativeBridge.nativeDispatchViewDrawer(openDrawerId, false);
                        }
                    }
                }
            }
        }
        if (action == MotionEvent.ACTION_UP
                || action == MotionEvent.ACTION_CANCEL) {
            pressedHostClickObjectId = 0;
            activeOwner = OWNER_NONE;
            candidateOwner = OWNER_NONE;
            scrollTarget = null;
            rawTouchSuppressed = false;
            rawGuestGesture = false;
            modalRawGuest = false;
            drawerScrimTap = false;
        }
        host.performClick();
        return true;
    }

    public boolean onGenericMotionEvent(MotionEvent event) {
        if (store.frame() == null || event == null) return false;
        float[] axes = new float[64];
        for (int axis = 0; axis < axes.length; axis++) {
            axes[axis] = event.getAxisValue(axis);
        }
        NativeBridge.nativeDispatchGenericMotion(
                event.getAction(), event.getDownTime(), event.getEventTime(),
                axes, event.getMetaState(), event.getSource(), event.getFlags());
        return true;
    }

    /** 最顶层 Dialog/PopupWindow 叠加层的回灌 token；无弹层返回 0。 */
    public int topOverlayToken() {
        SceneLayer layer = overlay.activeOverlayLayer();
        SceneNode root = layer == null ? null : store.node(layer.rootId);
        if (root != null && root.overlayToken() != 0) return root.overlayToken();
        int token = 0;
        for (SceneLayer candidate : store.index().layers()) {
            if (!candidate.visible) continue;
            SceneNode node = store.node(candidate.rootId);
            if (node != null && node.overlayToken() != 0) {
                token = node.overlayToken();
            }
        }
        return token;
    }

    /** BACK 键优先关闭顶层弹层（AOSP Dialog/PopupWindow 焦点语义）。 */
    public boolean dismissTopOverlayByBack() {
        int token = topOverlayToken();
        if (token == 0) return false;
        NativeBridge.nativeDispatchPopupEvent(token, 1, 0);
        return true;
    }

    public boolean dispatchKeyEvent(android.view.KeyEvent event) {
        if (event == null) return false;
        // 顶层弹层（Dialog/PopupWindow）持有焦点时，BACK 属于弹层：抬起时
        // 走弹层 token 回灌关闭（guest Dialog.cancel()/PopupWindow.dismiss），
        // 不再把 BACK 交给底层 Activity，避免 sheet 无法返回。
        if (event.getKeyCode() == android.view.KeyEvent.KEYCODE_BACK) {
            int modalToken = topOverlayToken();
            if (modalToken != 0) {
                if (event.getAction() == android.view.KeyEvent.ACTION_UP) {
                    NativeBridge.nativeDispatchPopupEvent(modalToken, 1, 0);
                }
                return true;
            }
        }
        switch (event.getKeyCode()) {
            case android.view.KeyEvent.KEYCODE_BACK:
            case android.view.KeyEvent.KEYCODE_HOME:
            case android.view.KeyEvent.KEYCODE_APP_SWITCH:
            case android.view.KeyEvent.KEYCODE_VOLUME_UP:
            case android.view.KeyEvent.KEYCODE_VOLUME_DOWN:
            case android.view.KeyEvent.KEYCODE_VOLUME_MUTE:
            case android.view.KeyEvent.KEYCODE_POWER:
                return false;
            default:
                break;
        }
        if (editor.isVisible() && editor.view() != null
                && editor.view().isFocused()) {
            // Hardware/IME keys belong to the host editor proxy while it is
            // active; InputRouter still saw the event first.
            return false;
        }
        NativeBridge.nativeDispatchKeyEvent(event.getAction(), event.getKeyCode(),
                event.getRepeatCount(), event.getDownTime(), event.getEventTime(),
                event.getMetaState(), event.getDeviceId(), event.getScanCode(),
                event.getSource(), event.getFlags());
        return true;
    }

    public void onImeText(int objectId, String text, int selectionStart,
                          int selectionEnd, int eventKind) {
        if (blockedByFocusScope(objectId)) return;
        long start = System.nanoTime();
        NativeBridge.nativeDispatchImeText(objectId, text, selectionStart,
                selectionEnd, eventKind);
        hostViews.dispatchInput(objectId, new SceneRoutedEvent(
                SceneRoutedEvent.TYPE_TEXT, objectId, selectionStart,
                selectionEnd, eventKind, text));
        diagnostics.recordInputToGuest(System.nanoTime() - start);
    }

    public void onImeAction(int objectId, int actionId) {
        if (blockedByFocusScope(objectId)) return;
        long start = System.nanoTime();
        NativeBridge.nativeDispatchImeAction(objectId, actionId);
        hostViews.dispatchInput(objectId, new SceneRoutedEvent(
                SceneRoutedEvent.TYPE_EDITOR_ACTION, objectId, 0f, 0f,
                actionId, ""));
        diagnostics.recordInputToGuest(System.nanoTime() - start);
    }

    private boolean isHostEditable(SceneNode node) {
        return node != null && node.isHostViewPath() && node.isEditable()
                && (node.flags & SceneSemantics.FLAG_ENABLED) != 0;
    }

    /** A modal/popup focus scope restricts semantic input to its own layer. */
    private boolean blockedByFocusScope(int objectId) {
        // 与触摸路径保持同一口径：取当前最上层 overlay 的 focus scope。
        // 这允许 Dialog 内再弹出的 PopupWindow 接收输入；没有 overlay 时
        // Drawer/后台 App 的语义动作不受限制（由触摸 hit-chain 控制）。
        SceneLayer scope = overlay.activeOverlayLayer();
        if (scope == null) return false;
        SceneNode target = store.node(objectId);
        return target != null
                && target.layerId != overlay.focusLayerId(scope);
    }

    private boolean isHostSeekOrRating(SceneNode node) {
        if (node == null || !node.isHostViewPath()
                || node.semanticRole != SceneSemantics.SCENE_ROLE_RANGE
                || (node.flags & SceneSemantics.FLAG_ENABLED) == 0) {
            return false;
        }
        int widget = node.platformWidget();
        return widget == SceneSemantics.PLATFORM_WIDGET_SEEK_BAR
                || widget == SceneSemantics.PLATFORM_WIDGET_RATING_BAR;
    }

    private boolean isHostPicker(SceneNode node) {
        if (node == null || !node.isHostViewPath()
                || node.semanticRole != SceneSemantics.SCENE_ROLE_RANGE
                || (node.flags & SceneSemantics.FLAG_ENABLED) == 0) {
            return false;
        }
        int widget = node.platformWidget();
        if (widget != SceneSemantics.PLATFORM_WIDGET_DATE_PICKER
                && widget != SceneSemantics.PLATFORM_WIDGET_TIME_PICKER
                && widget != SceneSemantics.PLATFORM_WIDGET_CALENDAR_VIEW) {
            return false;
        }
        return hostViews.viewFor(node.objectId) != null;
    }

    /**
     * DatePicker/TimePicker have no coordinate-to-value semantic; their real
     * Android views own the calendar/clock hit testing. Forward the gesture to
     * that host view and let its date/time listener feed values back through the
     * Scene field channel. Coordinates are converted to the host wrapper's local
     * space so scaled/rotated nodes keep the same hit geometry as Scene.
     */
    private void dispatchHostPickerTouch(MotionEvent event) {
        View picker = hostViews.viewFor(hostPickerObjectId);
        SceneNode node = store.node(hostPickerObjectId);
        if (picker == null || node == null) return;
        // HostViewBinder sets the picker's X/Y from the Scene origin, and picker
        // nodes are direct children of the host frame, so its full matrix maps
        // scene-local touch coordinates straight into picker-local coordinates.
        // Do not subtract the origin here as well: the matrix translation already
        // carries it and would otherwise be applied twice.
        float x = event.getX();
        float y = event.getY();
        Matrix inverse = new Matrix();
        if (picker.getMatrix().invert(inverse)) {
            float[] point = {x, y};
            inverse.mapPoints(point);
            x = point[0];
            y = point[1];
        }
        MotionEvent local = MotionEvent.obtain(event);
        local.setLocation(x, y);
        picker.dispatchTouchEvent(local);
        local.recycle();
    }

    private boolean isHostSemanticClick(SceneNode node) {
        return node != null && node.isHostViewPath() && node.isClickable()
                && (node.flags & SceneSemantics.FLAG_ENABLED) != 0
                && !node.isEditable() && !isHostSeekOrRating(node);
    }

    private void beginHostRangeGesture(SceneNode node, MotionEvent event) {
        hostRangeObjectId = node.objectId;
        hostRangeIsRating =
                node.platformWidget() == SceneSemantics.PLATFORM_WIDGET_RATING_BAR;
        hostRangeLastProgress = Integer.MIN_VALUE;
        hostRangeLastMilliRating = Integer.MIN_VALUE;
        if (!hostRangeIsRating) {
            semanticSeek(node.objectId, hostRangeProgress(node, event.getX()), 1);
        }
        updateHostRangeGesture(node, event.getX());
    }

    private void updateHostRangeGesture(SceneNode node, float x) {
        if (node == null || hostRangeObjectId == 0) return;
        if (hostRangeIsRating) {
            int rating = hostRangeMilliRating(node, x);
            if (rating != hostRangeLastMilliRating) {
                hostRangeLastMilliRating = rating;
                semanticRating(node.objectId, rating);
            }
        } else {
            int progress = hostRangeProgress(node, x);
            if (progress != hostRangeLastProgress) {
                hostRangeLastProgress = progress;
                semanticSeek(node.objectId, progress, 0);
            }
        }
    }

    private void finishHostRangeGesture() {
        if (hostRangeObjectId == 0) return;
        final int objectId = hostRangeObjectId;
        SceneNode node = store.node(objectId);
        if (!hostRangeIsRating) {
            int progress = hostRangeLastProgress != Integer.MIN_VALUE
                    ? hostRangeLastProgress
                    : (node != null ? Math.max(0, node.progress) : 0);
            semanticSeek(objectId, progress, 2);
        }
        hostRangeObjectId = 0;
        hostRangeIsRating = false;
        hostRangeLastProgress = Integer.MIN_VALUE;
        hostRangeLastMilliRating = Integer.MIN_VALUE;
    }

    private int hostRangeProgress(SceneNode node, float x) {
        float min = hostRangeMin(node);
        float max = hostRangeMax(node);
        float value = min + (max - min) * hostRangeFraction(node, x);
        return Math.round(value);
    }

    private int hostRangeMilliRating(SceneNode node, float x) {
        float min = hostRangeMin(node);
        float max = hostRangeMax(node);
        float value = min + (max - min) * hostRangeFraction(node, x);
        return Math.round(value * 1000f);
    }

    private float hostRangeMin(SceneNode node) {
        return node.accessibilityRangeType != SceneSemantics.RANGE_NONE
                ? node.accessibilityRangeMin : 0f;
    }

    private float hostRangeMax(SceneNode node) {
        float min = hostRangeMin(node);
        if (node.accessibilityRangeType != SceneSemantics.RANGE_NONE
                && node.accessibilityRangeMax > min) {
            return node.accessibilityRangeMax;
        }
        if (node.platformWidget() == SceneSemantics.PLATFORM_WIDGET_RATING_BAR) {
            return node.numStars > 0 ? node.numStars : 5f;
        }
        return node.progressMax > 0 ? node.progressMax : 100f;
    }

    private float hostRangeFraction(SceneNode node, float x) {
        int width = node.bounds[2] - node.bounds[0];
        if (width <= 0) return 0f;
        float[] origin = geometry.absoluteOrigin(node);
        float fraction = (x - origin[0]) / width;
        return Math.max(0f, Math.min(1f, fraction));
    }

    private int drawerWidth() {
        SceneNode surface = overlay.drawerSurfaceNode();
        int width = surface == null ? 0 : geometry.width(surface);
        return width > 0 ? width : Math.max(1, host.getWidth());
    }

    private void dispatchRawTouch(MotionEvent event) {
        if ((modalGesture && !modalRawGuest) || event == null) return;
        int count = Math.min(16, event.getPointerCount());
        float[] xs = new float[count];
        float[] ys = new float[count];
        int[] ids = new int[count];
        for (int i = 0; i < count; i++) {
            xs[i] = event.getX(i);
            ys[i] = event.getY(i);
            ids[i] = event.getPointerId(i);
        }
        android.util.Log.i("NestVmInputRoute", "dispatchRaw action=" + event.getAction() + " xy=" + xs[0] + "," + ys[0]);
        long start = System.nanoTime();
        NativeBridge.nativeDispatchTouch(event.getAction(), count,
                event.getDownTime(), event.getEventTime(), xs, ys, ids,
                event.getMetaState(), event.getSource(), event.getFlags());
        diagnostics.recordInputToGuest(System.nanoTime() - start);
        scheduleOverscrollCapture(OVERSCROLL_SLOT_FAST, 8);
        scheduleOverscrollCapture(OVERSCROLL_SLOT_SLOW, 32);
    }

    /**
     * 排一次延迟 overscroll 抓取。每个延迟槽同时只保留一个待执行任务：拖拽期间每条
     * MOVE 原本各自排两次（8ms + 32ms），一次手势能堆出几十次 JNI 调用；合并后槽位在
     * 任务触发前不再重复排队，单次触摸的抓取时序与原来完全一致。
     */
    private void scheduleOverscrollCapture(int slot, long delayMs) {
        if ((overscrollSlotsScheduled & slot) != 0) return;
        overscrollSlotsScheduled |= slot;
        host.postDelayed(() -> {
            overscrollSlotsScheduled &= ~slot;
            captureTransientOverscroll();
        }, delayMs);
    }

    private void dispatchRawTouchCancel(MotionEvent source) {
        if ((modalGesture && !modalRawGuest) || source == null) return;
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
        viewport.updateTransientOverscroll(overscroll[1], overscroll[2]);
        host.invalidate();
    }

    private String hitChildrenSummary(SceneNode hit) {
        StringBuilder sb = new StringBuilder("[");
        for (SceneNode c : store.children(hit.objectId)) {
            sb.append(c.objectId).append(':').append(c.className)
              .append(":f").append(c.flags).append(":r").append(c.semanticRole)
              .append(":p").append(c.renderPath).append(":b")
              .append(java.util.Arrays.toString(c.bounds)).append(" child=")
              .append(store.children(c.objectId).size()).append("; ");
        }
        return sb.append(']').toString();
    }
}
