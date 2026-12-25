package com.nestvm.host.scene.controller;

import android.content.Context;
import android.os.SystemClock;
import android.view.ViewConfiguration;
import android.widget.OverScroller;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;

import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

/**
 * Owns SCROLLABLE viewport offsets, platform fling interpolation and
 * Android-style stretch overscroll. Guest View / plugin video is the semantic
 * range source; the host only renders, interpolates during the gesture, and
 * feeds the settled scroll offset back to the viewport owner once the
 * gesture/fling ends.
 */
public final class ViewportController {
    public interface Listener {
        void onViewportChanged();
        void postFrame(Runnable runnable);
    }

    /** Spring constants approximating Android's stretch EdgeEffect settle. */
    private static final float SPRING_STIFFNESS = 320f;
    private static final float SPRING_DAMPING_RATIO = 0.78f;

    private final Context context;
    private final SceneStore store;
    private final Listener listener;
    private final OverScroller flingScroller;
    private final int minFlingVelocity;
    private final int maxFlingVelocity;
    private final Map<Integer, int[]> offsets = new HashMap<>();
    private final Map<Integer, int[]> guestOffsets = new HashMap<>();
    private final Map<Integer, int[]> pendingSync = new HashMap<>();
    private final Map<Integer, float[]> overscrolls = new HashMap<>();
    private int version;
    private int flingNodeId;
    private int flingAxis = 1;
    private int springNodeId;
    private float springVelocityX;
    private float springVelocityY;
    private long springLastUptime;
    private boolean springActive;
    private int transientOverscrollX;
    private int transientOverscrollY;
    private long transientOverscrollAt;

    private final Runnable flingStep = new Runnable() {
        @Override
        public void run() {
            if (flingNodeId == 0) return;
            int nodeId = flingNodeId;
            SceneNode node = store.node(nodeId);
            if (node == null || node.scrollRange[flingAxis] <= 0) {
                finishFling();
                return;
            }
            if (!flingScroller.computeScrollOffset()) {
                finishFling();
                return;
            }
            final int max = Math.max(0, node.scrollRange[flingAxis]);
            final int raw = flingAxis == 0
                    ? flingScroller.getCurrX() : flingScroller.getCurrY();
            final int clamped = clamp(raw, 0, max);
            final int overflow = raw - clamped;
            int[] offset = ensureOffset(nodeId);
            boolean changed = offset[flingAxis] != clamped;
            offset[flingAxis] = clamped;
            if (overflow != 0) {
                // Direct-install fling hitting an edge produces a transient
                // stretch then springs back; stop ballistic motion at the edge.
                float[] over = ensureOverscroll(nodeId);
                over[flingAxis] += overflow;
                changed = true;
                flingScroller.forceFinished(true);
                flingNodeId = 0;
                springNodeId = nodeId;
                springVelocityX = 0f;
                springVelocityY = 0f;
                startSpring(nodeId);
                syncOwner(nodeId);
                if (changed) notifyViewportChanged();
                return;
            }
            if (changed) notifyViewportChanged();
            listener.postFrame(this);
        }
    };

    private final Runnable springStep = new Runnable() {
        @Override
        public void run() {
            if (!springActive || springNodeId == 0) return;
            float[] over = overscrolls.get(springNodeId);
            if (over == null) {
                springActive = false;
                springNodeId = 0;
                return;
            }
            long now = SystemClock.uptimeMillis();
            long elapsedMs = now - springLastUptime;
            if (elapsedMs <= 0) {
                listener.postFrame(this);
                return;
            }
            float dt = Math.min(0.032f, elapsedMs / 1000f);
            springLastUptime = now;
            final float damping = 2f * SPRING_DAMPING_RATIO
                    * (float) Math.sqrt(SPRING_STIFFNESS);
            springVelocityX += (-SPRING_STIFFNESS * over[0] - damping * springVelocityX) * dt;
            springVelocityY += (-SPRING_STIFFNESS * over[1] - damping * springVelocityY) * dt;
            over[0] += springVelocityX * dt;
            over[1] += springVelocityY * dt;
            boolean done = Math.abs(over[0]) < 0.5f && Math.abs(springVelocityX) < 5f
                    && Math.abs(over[1]) < 0.5f && Math.abs(springVelocityY) < 5f;
            if (done) {
                over[0] = 0f;
                over[1] = 0f;
                springVelocityX = 0f;
                springVelocityY = 0f;
                springActive = false;
                springNodeId = 0;
            }
            notifyViewportChanged();
            if (!done) listener.postFrame(this);
        }
    };

    public ViewportController(Context context, SceneStore store, Listener listener) {
        this.context = context;
        this.store = store;
        this.listener = listener;
        this.flingScroller = new OverScroller(context);
        ViewConfiguration vc = ViewConfiguration.get(context);
        this.minFlingVelocity = Math.max(1, vc.getScaledMinimumFlingVelocity());
        this.maxFlingVelocity = Math.max(minFlingVelocity,
                vc.getScaledMaximumFlingVelocity());
    }

    public int version() {
        return version;
    }

    public int offsetX(int nodeId) {
        int[] offset = offsets.get(nodeId);
        return offset == null ? 0 : offset[0];
    }

    public int offsetY(int nodeId) {
        int[] offset = offsets.get(nodeId);
        return offset == null ? 0 : offset[1];
    }

    /** Signed raw stretch distance: negative = top/left, positive = bottom/right. */
    public float overscrollX(int nodeId) {
        float[] over = overscrolls.get(nodeId);
        return over == null ? 0f : over[0];
    }

    public float overscrollY(int nodeId) {
        float[] over = overscrolls.get(nodeId);
        return over == null ? 0f : over[1];
    }

    public boolean hasOverscroll(int nodeId) {
        float[] over = overscrolls.get(nodeId);
        return over != null && (over[0] != 0f || over[1] != 0f);
    }

    public void onSceneCommitted() {
        Set<Integer> live = new HashSet<>();
        boolean changed = false;
        for (SceneNode node
                : store.index().nodesWithRole(SceneSemantics.SCENE_ROLE_SCROLLABLE)) {
            live.add(node.objectId);
            int[] offset = offsets.get(node.objectId);
            int[] guest = {node.scrollOffset[0], node.scrollOffset[1]};
            int[] lastGuest = guestOffsets.get(node.objectId);
            int[] pending = pendingSync.get(node.objectId);
            if (offset == null) {
                offset = new int[] {guest[0], guest[1]};
                offsets.put(node.objectId, offset);
                changed = true;
            } else if (pending != null) {
                // 本地 viewport 已把最终 scrollTo 回灌给 guest。等它的 scene
                // 回声到达前，不能用 guest 的旧/滞后 offset 覆盖正在滑动的
                // 本地插值；匹配即消费回声。
                if (guest[0] == pending[0] && guest[1] == pending[1]) {
                    pendingSync.remove(node.objectId);
                }
            } else if (lastGuest == null
                    || lastGuest[0] != guest[0]
                    || lastGuest[1] != guest[1]) {
                if (offset[0] != guest[0] || offset[1] != guest[1]) {
                    offset[0] = guest[0];
                    offset[1] = guest[1];
                    changed = true;
                }
            }
            guestOffsets.put(node.objectId, guest);
            int clampedX = clamp(offset[0], 0, Math.max(0, node.scrollRange[0]));
            int clampedY = clamp(offset[1], 0, Math.max(0, node.scrollRange[1]));
            if (clampedX != offset[0] || clampedY != offset[1]) {
                offset[0] = clampedX;
                offset[1] = clampedY;
                changed = true;
            }
        }
        if (offsets.size() != live.size()) {
            offsets.keySet().retainAll(live);
            guestOffsets.keySet().retainAll(live);
            changed = true;
        }
        if (overscrolls.keySet().retainAll(live)) changed = true;
        pendingSync.keySet().retainAll(live);
        if (flingNodeId != 0 && !live.contains(flingNodeId)) {
            stopFling();
        }
        if (springActive && !live.contains(springNodeId)) {
            springActive = false;
            springNodeId = 0;
        }
        if (changed) notifyViewportChanged();
    }

    /** Keeps the old programmatic entry point semantics (clamped scroll). */
    public boolean scrollBy(int nodeId, int dx, int dy) {
        SceneNode node = store.node(nodeId);
        if (node == null || node.semanticRole != SceneSemantics.SCENE_ROLE_SCROLLABLE) {
            return false;
        }
        int[] offset = ensureOffset(nodeId);
        int nextX = clamp(offset[0] + dx, 0, Math.max(0, node.scrollRange[0]));
        int nextY = clamp(offset[1] + dy, 0, Math.max(0, node.scrollRange[1]));
        if (nextX == offset[0] && nextY == offset[1]) return false;
        offset[0] = nextX;
        offset[1] = nextY;
        notifyViewportChanged();
        return true;
    }

    /**
     * Host-owned drag scrolling with AOSP / Android 12+ stretch overscroll.
     * Dragging past an edge accumulates signed stretch distance instead of
     * dropping the gesture, and dragging back consumes stretch before content.
     */
    public boolean dragScrollBy(int nodeId, int dx, int dy) {
        SceneNode node = store.node(nodeId);
        if (node == null
                || node.semanticRole != SceneSemantics.SCENE_ROLE_SCROLLABLE) {
            return false;
        }
        if (node.scrollRange[0] <= 0 && node.scrollRange[1] <= 0) return false;
        if (flingNodeId == nodeId) stopFling();
        if (springActive && springNodeId == nodeId) stopSpring();
        int[] offset = ensureOffset(nodeId);
        float[] over = ensureOverscroll(nodeId);
        boolean changed = false;
        if (dx != 0 && node.scrollRange[0] > 0) {
            changed |= dragAxis(offset, 0, node.scrollRange[0], dx, over, 0);
        }
        if (dy != 0 && node.scrollRange[1] > 0) {
            changed |= dragAxis(offset, 1, node.scrollRange[1], dy, over, 1);
        }
        if (changed) {
            notifyViewportChanged();
        }
        return changed;
    }

    private static boolean dragAxis(int[] offset, int axis, int range,
                                    int delta, float[] over, int overIndex) {
        boolean changed = false;
        float currentOver = over[overIndex];
        if (delta != 0 && currentOver != 0f
                && Math.signum(delta) != Math.signum(currentOver)) {
            float remaining = currentOver + delta;
            if (Math.abs(remaining) < 0.5f) {
                over[overIndex] = 0f;
                delta = Math.round(remaining);
                changed = true;
            } else if (Math.signum(remaining) == Math.signum(currentOver)) {
                over[overIndex] = remaining;
                return true;
            } else {
                over[overIndex] = 0f;
                delta = Math.round(remaining);
                changed = true;
            }
        }
        if (delta != 0) {
            int before = offset[axis];
            int desired = before + delta;
            int clamped = clamp(desired, 0, range);
            if (desired != clamped) {
                over[overIndex] += (desired - clamped);
                offset[axis] = clamped;
                changed = true;
            } else if (clamped != before) {
                offset[axis] = clamped;
                changed = true;
            }
        }
        return changed;
    }

    /**
     * Ends a drag: stretch springs back when past an edge, otherwise use the
     * platform OverScroller for the same fling curve as a direct install.
     */
    public void finishDrag(int nodeId, float velocityX, float velocityY) {
        if (nodeId == 0) return;
        SceneNode node = store.node(nodeId);
        if (node == null
                || node.semanticRole != SceneSemantics.SCENE_ROLE_SCROLLABLE) {
            return;
        }
        if (hasOverscroll(nodeId)) {
            syncOwner(nodeId);
            startSpring(nodeId);
            return;
        }
        boolean horizontal = Math.abs(velocityX) > Math.abs(velocityY);
        float velocity = horizontal ? velocityX : velocityY;
        int axis = horizontal ? 0 : 1;
        if (Math.abs(velocity) >= minFlingVelocity
                && node.scrollRange[axis] > 0) {
            startFling(nodeId, velocityX, velocityY);
        } else {
            syncOwner(nodeId);
        }
    }

    public void startFling(int nodeId, float velocityY) {
        startFling(nodeId, 0f, velocityY);
    }

    public void startFling(int nodeId, float velocityX, float velocityY) {
        SceneNode node = store.node(nodeId);
        boolean horizontal = Math.abs(velocityX) > Math.abs(velocityY);
        int axis = horizontal ? 0 : 1;
        float velocityRaw = horizontal ? velocityX : velocityY;
        if (node == null || node.scrollRange[axis] <= 0
                || Math.abs(velocityRaw) < minFlingVelocity) {
            resetFling(0);
            syncOwner(nodeId);
            return;
        }
        stopSpring();
        flingAxis = axis;
        int velocity = Math.round(-velocityRaw);
        velocity = Math.max(-maxFlingVelocity, Math.min(maxFlingVelocity, velocity));
        int width = Math.max(1, node.bounds[2] - node.bounds[0]);
        int height = Math.max(1, node.bounds[3] - node.bounds[1]);
        int overX = Math.max(16, width / 2);
        int overY = Math.max(16, height / 2);
        int[] offset = currentOffset(node);
        flingScroller.forceFinished(true);
        flingScroller.fling(offset[0], offset[1],
                horizontal ? velocity : 0, horizontal ? 0 : velocity,
                0, Math.max(0, node.scrollRange[0]),
                0, Math.max(0, node.scrollRange[1]), overX, overY);
        flingNodeId = nodeId;
        listener.postFrame(flingStep);
    }

    private void finishFling() {
        int nodeId = flingNodeId;
        resetFling(0);
        syncOwner(nodeId);
    }

    private void resetFling(int nodeId) {
        flingScroller.forceFinished(true);
        flingNodeId = nodeId;
    }

    public void stopFling() {
        if (flingNodeId != 0) {
            finishFling();
        }
        if (springActive) stopSpring();
    }

    public int flingNodeId() {
        return flingNodeId;
    }

    private void startSpring(int nodeId) {
        float[] over = overscrolls.get(nodeId);
        if (over == null || (over[0] == 0f && over[1] == 0f)) return;
        springNodeId = nodeId;
        springVelocityX = 0f;
        springVelocityY = 0f;
        springLastUptime = SystemClock.uptimeMillis();
        springActive = true;
        listener.postFrame(springStep);
    }

    private void stopSpring() {
        if (!springActive) return;
        boolean changed = false;
        for (float[] over : overscrolls.values()) {
            if (over[0] != 0f || over[1] != 0f) {
                over[0] = 0f;
                over[1] = 0f;
                changed = true;
            }
        }
        springActive = false;
        springNodeId = 0;
        springVelocityX = 0f;
        springVelocityY = 0f;
        if (changed) notifyViewportChanged();
    }

    private void notifyViewportChanged() {
        version++;
        listener.onViewportChanged();
    }

    private int[] currentOffset(SceneNode node) {
        int[] offset = offsets.get(node.objectId);
        if (offset != null) return offset;
        int[] initial = new int[] {
                clamp(node.scrollOffset[0], 0, Math.max(0, node.scrollRange[0])),
                clamp(node.scrollOffset[1], 0, Math.max(0, node.scrollRange[1]))};
        offsets.put(node.objectId, initial);
        return initial;
    }

    private int[] ensureOffset(int nodeId) {
        int[] offset = offsets.get(nodeId);
        if (offset == null) {
            offset = new int[2];
            offsets.put(nodeId, offset);
        }
        return offset;
    }

    private float[] ensureOverscroll(int nodeId) {
        float[] over = overscrolls.get(nodeId);
        if (over == null) {
            over = new float[2];
            overscrolls.put(nodeId, over);
        }
        return over;
    }

    public void updateTransientOverscroll(int x, int y) {
        if (x == 0 && y == 0) return;
        transientOverscrollX = x;
        transientOverscrollY = y;
        transientOverscrollAt = SystemClock.uptimeMillis();
    }

    public int transientOverscrollX() {
        return transientOverscrollX;
    }

    public int transientOverscrollY() {
        return transientOverscrollY;
    }

    public long transientOverscrollAt() {
        return transientOverscrollAt;
    }

    public void clearTransientOverscroll() {
        transientOverscrollAt = 0;
        transientOverscrollX = 0;
        transientOverscrollY = 0;
    }

    /**
     * 本地 viewport 手势/fling 结束后，把 clamp 后的最终 offset 回灌给
     * Guest View（offset/range 的语义 owner）。HOST_PLUGIN 的滚动状态由
     * 插件自身维护，不经过这条通道。
     */
    public void syncOwner(int nodeId) {
        if (nodeId == 0) return;
        SceneNode node = store.node(nodeId);
        if (node == null
                || node.semanticRole != SceneSemantics.SCENE_ROLE_SCROLLABLE
                || node.viewportOwner != SceneSemantics.VIEWPORT_OWNER_GUEST_VIEW) {
            return;
        }
        int[] offset = offsets.get(nodeId);
        if (offset == null) return;
        if (offset[0] == node.scrollOffset[0]
                && offset[1] == node.scrollOffset[1]) {
            return;
        }
        pendingSync.put(nodeId, new int[] {offset[0], offset[1]});
        NativeBridge.nativeDispatchViewScroll(nodeId, offset[0], offset[1]);
    }

    private static int clamp(int value, int min, int max) {
        return Math.max(min, Math.min(max, value));
    }
}
