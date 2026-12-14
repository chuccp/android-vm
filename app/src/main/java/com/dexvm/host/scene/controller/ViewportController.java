package com.dexvm.host.scene.controller;

import android.os.SystemClock;

import com.dexvm.host.NativeBridge;
import com.dexvm.host.scene.model.SceneNode;
import com.dexvm.host.scene.model.SceneSemantics;
import com.dexvm.host.scene.model.SceneStore;

import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

/**
 * Owns SCROLLABLE viewport offsets, fling interpolation and clamping.
 * Guest View / plugin video is the semantic range source; the host only
 * renders, interpolates during the gesture, and feeds the settled scroll
 * offset back to the viewport owner once the gesture/fling ends.
 */
public final class ViewportController {
    public interface Listener {
        void onViewportChanged();
        void postFrame(Runnable runnable);
    }

    private final SceneStore store;
    private final Listener listener;
    private final Map<Integer, int[]> offsets = new HashMap<>();
    private final Map<Integer, int[]> guestOffsets = new HashMap<>();
    private final Map<Integer, int[]> pendingSync = new HashMap<>();
    private int version;
    private int flingNodeId;
    private float flingVelocity;
    private int transientOverscrollX;
    private int transientOverscrollY;
    private long transientOverscrollAt;

    private final Runnable flingStep = new Runnable() {
        @Override
        public void run() {
            if (Math.abs(flingVelocity) < 40f) {
                syncOwner(flingNodeId);
                flingVelocity = 0f;
                flingNodeId = 0;
                return;
            }
            SceneNode node = store.node(flingNodeId);
            if (node == null || node.scrollRange[1] <= 0) {
                syncOwner(flingNodeId);
                flingVelocity = 0f;
                flingNodeId = 0;
                return;
            }
            int delta = (int) (flingVelocity * 0.016f);
            int before = offsetY(flingNodeId);
            scrollBy(flingNodeId, 0, -delta);
            if (offsetY(flingNodeId) == before) {
                syncOwner(flingNodeId);
                flingVelocity = 0f;
                flingNodeId = 0;
                return;
            }
            flingVelocity *= 0.92f;
            listener.postFrame(this);
        }
    };

    public ViewportController(SceneStore store, Listener listener) {
        this.store = store;
        this.listener = listener;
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
        pendingSync.keySet().retainAll(live);
        if (flingNodeId != 0 && !live.contains(flingNodeId)) {
            stopFling();
        }
        if (changed) {
            version++;
            listener.onViewportChanged();
        }
    }

    public boolean scrollBy(int nodeId, int dx, int dy) {
        SceneNode node = store.node(nodeId);
        if (node == null || node.semanticRole != SceneSemantics.SCENE_ROLE_SCROLLABLE) {
            return false;
        }
        int[] offset = offsets.get(nodeId);
        if (offset == null) {
            offset = new int[2];
            offsets.put(nodeId, offset);
        }
        int nextX = clamp(offset[0] + dx, 0, Math.max(0, node.scrollRange[0]));
        int nextY = clamp(offset[1] + dy, 0, Math.max(0, node.scrollRange[1]));
        if (nextX == offset[0] && nextY == offset[1]) return false;
        offset[0] = nextX;
        offset[1] = nextY;
        version++;
        listener.onViewportChanged();
        return true;
    }

    public void startFling(int nodeId, float velocityY) {
        SceneNode node = store.node(nodeId);
        if (node == null || node.scrollRange[1] <= 0
                || Math.abs(velocityY) < 200f) {
            return;
        }
        flingNodeId = nodeId;
        flingVelocity = velocityY;
        listener.postFrame(flingStep);
    }

    public void stopFling() {
        syncOwner(flingNodeId);
        flingVelocity = 0f;
        flingNodeId = 0;
    }

    public int flingNodeId() {
        return flingNodeId;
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
