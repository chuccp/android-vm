package com.nestvm.host.scene.geometry;

import android.graphics.Rect;

import com.nestvm.host.scene.controller.ViewportController;
import com.nestvm.host.scene.model.SceneLayer;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;

/**
 * The single coordinate, transform, z-order and clip calculation surface.
 *
 * <p>几何查询在每帧每个节点上会被频密调用（分层绘制、裁剪、命中测试）。缓存全部用
 * 原始类型开放寻址数组实现：避免 HashMap&lt;Integer,...&gt; 自动装箱与临时数组分配，
 * 帧内主线程绘制不再产生 GC 压力。
 */
public final class SceneGeometry {
    private static final int CACHE_BITS = 12;
    private static final int CACHE_SIZE = 1 << CACHE_BITS;
    private static final int CACHE_MASK = CACHE_SIZE - 1;

    private final SceneStore store;
    private final ViewportController viewport;
    private int viewWidth;
    private int viewHeight;
    private long cacheToken = Long.MIN_VALUE;
    private int cacheEpoch = 1;
    private int drawerOverrideNodeId;
    private float drawerOverrideProgress = -1f;

    // origin 缓存
    private final int[] originKey = new int[CACHE_SIZE];
    private final int[] originEpoch = new int[CACHE_SIZE];
    private final float[] originX = new float[CACHE_SIZE];
    private final float[] originY = new float[CACHE_SIZE];

    // effectiveAlpha 缓存
    private final int[] alphaKey = new int[CACHE_SIZE];
    private final int[] alphaEpoch = new int[CACHE_SIZE];
    private final float[] alphaValue = new float[CACHE_SIZE];

    // effectiveZ 缓存
    private final int[] zKey = new int[CACHE_SIZE];
    private final int[] zEpoch = new int[CACHE_SIZE];
    private final long[] zValue = new long[CACHE_SIZE];

    // ancestorClip 缓存：clipState 0=未算 1=无裁剪 2=有裁剪
    private final int[] aclipKey = new int[CACHE_SIZE];
    private final int[] aclipEpoch = new int[CACHE_SIZE];
    private final int[] aclipState = new int[CACHE_SIZE];
    private final int[] aclipL = new int[CACHE_SIZE];
    private final int[] aclipT = new int[CACHE_SIZE];
    private final int[] aclipR = new int[CACHE_SIZE];
    private final int[] aclipB = new int[CACHE_SIZE];

    // scrollViewportClip 缓存
    private final int[] vclipKey = new int[CACHE_SIZE];
    private final int[] vclipEpoch = new int[CACHE_SIZE];
    private final int[] vclipState = new int[CACHE_SIZE];
    private final int[] vclipL = new int[CACHE_SIZE];
    private final int[] vclipT = new int[CACHE_SIZE];
    private final int[] vclipR = new int[CACHE_SIZE];
    private final int[] vclipB = new int[CACHE_SIZE];

    public SceneGeometry(SceneStore store, ViewportController viewport) {
        this.store = store;
        this.viewport = viewport;
    }

    public void setViewSize(int width, int height) {
        if (width == viewWidth && height == viewHeight) return;
        viewWidth = width;
        viewHeight = height;
        invalidate();
    }

    public int viewWidth() {
        return viewWidth;
    }

    public int viewHeight() {
        return viewHeight;
    }

    public void invalidate() {
        cacheToken = Long.MIN_VALUE;
        if (++cacheEpoch == 0) cacheEpoch = 1;
    }

    /** Host-driven drawer presentation progress (0 closed .. 1 open). */
    public void setDrawerProgressOverride(int nodeId, float progress) {
        float clamped = Math.max(0f, Math.min(1f, progress));
        if (drawerOverrideNodeId == nodeId && drawerOverrideProgress == clamped) return;
        drawerOverrideNodeId = nodeId;
        drawerOverrideProgress = clamped;
        invalidate();
    }

    public void clearDrawerProgressOverride(int nodeId) {
        if (nodeId != 0 && nodeId != drawerOverrideNodeId) return;
        drawerOverrideNodeId = 0;
        drawerOverrideProgress = -1f;
        invalidate();
    }

    public boolean hasDrawerProgressOverride(int nodeId) {
        return nodeId != 0 && nodeId == drawerOverrideNodeId
                && drawerOverrideProgress >= 0f;
    }

    public float drawerProgressOverride(int nodeId) {
        return hasDrawerProgressOverride(nodeId) ? drawerOverrideProgress : -1f;
    }

    /** Effective drawer progress including host-driven drag/settle overrides. */
    public float drawerProgress(SceneNode drawer) {
        if (drawer == null) return 0f;
        if (hasDrawerProgressOverride(drawer.objectId)) {
            return drawerOverrideProgress;
        }
        if (drawer.drawerProgress > 0f) return drawer.drawerProgress;
        return drawer.drawerOpen ? 1f : 0f;
    }

    private void ensureCache() {
        long token = ((long) store.generation() << 32)
                ^ (viewport.version() & 0xFFFFFFFFL);
        if (token == cacheToken) return;
        cacheToken = token;
        if (++cacheEpoch == 0) cacheEpoch = 1;
    }

    private static int slotFor(int objectId, int salt) {
        int h = objectId * 0x9E3779B1;
        h ^= h >>> 16;
        h += salt * 0x85EBCA6B;
        h ^= h >>> 13;
        return h & CACHE_MASK;
    }

    /** 计算节点绝对原点（含 translation/滚动偏移/overscroll 拉伸），结果同时写入缓存。 */
    private int computeOrigin(SceneNode node) {
        int slot = slotFor(node.objectId, 1);
        if (originEpoch[slot] == cacheEpoch && originKey[slot] == node.objectId) {
            return slot;
        }
        // 先递归父节点（父节点的写入可能覆盖同一槽位，这里最后再写回自己）。
        float x = node.bounds[0] + node.matrix[2];
        float y = node.bounds[1] + node.matrix[5];
        SceneNode parent = node.parentId == -1 ? null : store.node(node.parentId);
        if (parent != null) {
            int pslot = computeOrigin(parent);
            float px = originX[pslot];
            float py = originY[pslot];
            x += px;
            y += py;
            if (parent.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
                x -= viewport.offsetX(parent.objectId);
                y -= viewport.offsetY(parent.objectId);
            }
            if (node.semanticRole == SceneSemantics.SCENE_ROLE_DRAWER
                    && node.objectId == drawerOverrideNodeId
                    && drawerOverrideProgress >= 0f) {
                int nodeWidth = width(node);
                int parentWidth = width(parent);
                if (node.drawerSide == SceneSemantics.DRAWER_SIDE_END) {
                    x = px + parentWidth
                            - Math.round(nodeWidth * drawerOverrideProgress);
                } else {
                    x = px - nodeWidth
                            + Math.round(nodeWidth * drawerOverrideProgress);
                }
                y = py;
            }
        }
        // overscroll 拉伸（Android 12+ stretch）
        if (node.parentId != -1) {
            SceneNode current = store.node(node.parentId);
            for (int depth = 0; current != null && depth < 128; depth++) {
                if (current.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
                    float overX = viewport.overscrollX(current.objectId);
                    float overY = viewport.overscrollY(current.objectId);
                    if (overX != 0f || overY != 0f) {
                        int oslot = computeOrigin(current);
                        float bx = originX[oslot];
                        float by = originY[oslot];
                        int vw = Math.max(1, width(current));
                        int vh = Math.max(1, height(current));
                        if (overX != 0f) {
                            float sx = 1f + stretchFraction(overX, vw);
                            float anchorX = overX < 0f ? bx : bx + vw;
                            x = anchorX + (x - anchorX) * sx;
                        }
                        if (overY != 0f) {
                            float sy = 1f + stretchFraction(overY, vh);
                            float anchorY = overY < 0f ? by : by + vh;
                            y = anchorY + (y - anchorY) * sy;
                        }
                    }
                }
                if (current.parentId == -1) break;
                current = store.node(current.parentId);
            }
        }
        slot = slotFor(node.objectId, 1);
        originKey[slot] = node.objectId;
        originEpoch[slot] = cacheEpoch;
        originX[slot] = x;
        originY[slot] = y;
        return slot;
    }

    /** 节点绝对原点 X（不分配数组，供热路径使用）。 */
    public float originX(SceneNode node) {
        if (node == null) return 0f;
        ensureCache();
        return originX[computeOrigin(node)];
    }

    /** 节点绝对原点 Y（不分配数组，供热路径使用）。 */
    public float originY(SceneNode node) {
        if (node == null) return 0f;
        ensureCache();
        return originY[computeOrigin(node)];
    }

    public float[] absoluteOrigin(SceneNode node) {
        if (node == null) return new float[] {0f, 0f};
        ensureCache();
        int slot = computeOrigin(node);
        return new float[] {originX[slot], originY[slot]};
    }

    public float effectiveAlpha(SceneNode node) {
        if (node == null) return 0f;
        ensureCache();
        int slot = slotFor(node.objectId, 2);
        if (alphaEpoch[slot] == cacheEpoch && alphaKey[slot] == node.objectId) {
            return alphaValue[slot];
        }
        SceneLayer layer = store.index().layer(node.layerId);
        if (layer != null && !layer.visible) {
            alphaKey[slot] = node.objectId;
            alphaEpoch[slot] = cacheEpoch;
            alphaValue[slot] = 0f;
            return 0f;
        }
        float alpha = 1f;
        SceneNode current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if ((current.flags & SceneSemantics.FLAG_VISIBLE) == 0) {
                alphaKey[slot] = node.objectId;
                alphaEpoch[slot] = cacheEpoch;
                alphaValue[slot] = 0f;
                return 0f;
            }
            alpha *= Math.max(0f, Math.min(1f, current.alpha));
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        slot = slotFor(node.objectId, 2);
        alphaKey[slot] = node.objectId;
        alphaEpoch[slot] = cacheEpoch;
        alphaValue[slot] = alpha;
        return alpha;
    }

    public boolean isEffectivelyVisible(SceneNode node) {
        if (node == null) return false;
        return effectiveAlpha(node) > 0f;
    }

    public long effectiveZ(SceneNode node) {
        if (node == null) return 0;
        ensureCache();
        int slot = slotFor(node.objectId, 3);
        if (zEpoch[slot] == cacheEpoch && zKey[slot] == node.objectId) {
            return zValue[slot];
        }
        long z = 0;
        SceneNode current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            z += Math.round((current.zOrder + current.elevation) * 1000f);
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        SceneLayer layer = store.index().layer(node.layerId);
        if (layer != null) z += (long) layer.zOrder * 1_000_000L;
        slot = slotFor(node.objectId, 3);
        zKey[slot] = node.objectId;
        zEpoch[slot] = cacheEpoch;
        zValue[slot] = z;
        return z;
    }

    /** Ancestor clipping excluding scrollable viewports (handled separately). */
    public Rect ancestorClip(SceneNode node) {
        Rect out = new Rect();
        return ancestorClip(node, out) ? out : null;
    }


    /**
     * 将节点的本地矩形 [0,0,w,h] 变换到根屏幕坐标（含自身与祖先 scale/rotation）。
     * 裁剪矩形必须与绘制使用同一套变换链，否则被缩放的祖先会返回
     * 未变换的访客坐标，导致 Canvas 裁剪错位。
     */
    public void transformedBounds(SceneNode node, int w, int h, int[] out) {
        float sx = scaleX(node);
        float sy = scaleY(node);
        float rot = rotationDegrees(node);
        boolean own = rot != 0f || sx != 1f || sy != 1f;
        float cos = own && rot != 0f ? (float) Math.cos(Math.toRadians(rot)) : 1f;
        float sin = own && rot != 0f ? (float) Math.sin(Math.toRadians(rot)) : 0f;
        float cx = w * 0.5f;
        float cy = h * 0.5f;
        float ox = originX(node);
        float oy = originY(node);
        float[] at = new float[6];
        boolean hasAt = ancestorTransform(node, at);
        float minX = Float.MAX_VALUE, minY = Float.MAX_VALUE;
        float maxX = -Float.MAX_VALUE, maxY = -Float.MAX_VALUE;
        for (int i = 0; i < 4; ++i) {
            float x = (i == 0 || i == 2) ? 0f : w;
            float y = (i < 2) ? 0f : h;
            if (own) {
                float dx = (x - cx) * sx;
                float dy = (y - cy) * sy;
                if (rot != 0f) {
                    float rx = dx * cos - dy * sin;
                    float ry = dx * sin + dy * cos;
                    dx = rx;
                    dy = ry;
                }
                x = dx + cx;
                y = dy + cy;
            }
            x += ox;
            y += oy;
            if (hasAt) {
                float tx = at[0] * x + at[1] * y + at[2];
                float ty = at[3] * x + at[4] * y + at[5];
                x = tx;
                y = ty;
            }
            if (x < minX) minX = x;
            if (y < minY) minY = y;
            if (x > maxX) maxX = x;
            if (y > maxY) maxY = y;
        }
        out[0] = (int) Math.floor(minX);
        out[1] = (int) Math.floor(minY);
        out[2] = (int) Math.ceil(maxX);
        out[3] = (int) Math.ceil(maxY);
    }

    /** 写入 out，返回是否存在祖先裁剪（热路径零分配）。 */
    public boolean ancestorClip(SceneNode node, Rect out) {
        if (node == null || node.parentId == -1) return false;
        ensureCache();
        int slot = slotFor(node.objectId, 4);
        if (aclipEpoch[slot] != cacheEpoch || aclipKey[slot] != node.objectId) {
            int state = 1;
            int l = 0, t = 0, r = 0, b = 0;
            SceneNode current = store.node(node.parentId);
            for (int depth = 0; current != null && depth < 128; depth++) {
                // AOSP clipChildren 语义：只有 clipChildren=true 的祖先才把
                // 自身 bounds 作为子树裁剪矩形；clipChildren=false（场景节点
                // 无 FLAG_CLIP_TO_BOUNDS）必须放行越界子项（如播放器时间文字
                // 越出 30dp 的 playSeekbarContainer）。
                if (current.semanticRole != SceneSemantics.SCENE_ROLE_SCROLLABLE &&
                    (current.flags & SceneSemantics.FLAG_CLIP_TO_BOUNDS) != 0) {
                    int w = current.bounds[2] - current.bounds[0];
                    int h = current.bounds[3] - current.bounds[1];
                    if (w > 0 && h > 0) {
                        int[] tb = new int[4];
                        transformedBounds(current, w, h, tb);
                        int cl = tb[0];
                        int ct = tb[1];
                        int cr = tb[2];
                        int cb = tb[3];
                        if (state == 1) {
                            l = cl; t = ct; r = cr; b = cb;
                            state = 2;
                        } else if (l < cr && cl < r && t < cb && ct < b) {
                            if (cl > l) l = cl;
                            if (ct > t) t = ct;
                            if (cr < r) r = cr;
                            if (cb < b) b = cb;
                        } else {
                            l = t = r = b = 0;
                            state = 2;
                        }
                    }
                }
                if (current.parentId == -1) break;
                current = store.node(current.parentId);
            }
            slot = slotFor(node.objectId, 4);
            aclipKey[slot] = node.objectId;
            aclipEpoch[slot] = cacheEpoch;
            aclipState[slot] = state;
            aclipL[slot] = l;
            aclipT[slot] = t;
            aclipR[slot] = r;
            aclipB[slot] = b;
        }
        if (aclipState[slot] == 1) return false;
        out.set(aclipL[slot], aclipT[slot], aclipR[slot], aclipB[slot]);
        return true;
    }

    /** Intersection of all scrollable ancestor viewports (fixed in root space). */
    public Rect scrollViewportClip(SceneNode node) {
        Rect out = new Rect();
        return scrollViewportClip(node, out) ? out : null;
    }

    /** 写入 out，返回是否存在滚动视口裁剪（热路径零分配）。 */
    public boolean scrollViewportClip(SceneNode node, Rect out) {
        if (node == null || node.parentId == -1) return false;
        ensureCache();
        int slot = slotFor(node.objectId, 5);
        if (vclipEpoch[slot] != cacheEpoch || vclipKey[slot] != node.objectId) {
            int state = 1;
            int l = 0, t = 0, r = 0, b = 0;
            SceneNode current = store.node(node.parentId);
            for (int depth = 0; current != null && depth < 128; depth++) {
                if (current.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
                    int w = current.bounds[2] - current.bounds[0];
                    int h = current.bounds[3] - current.bounds[1];
                    if (w > 0 && h > 0) {
                        int[] tb = new int[4];
                        transformedBounds(current, w, h, tb);
                        int cl = tb[0];
                        int ct = tb[1];
                        int cr = tb[2];
                        int cb = tb[3];
                        if (state == 1) {
                            l = cl; t = ct; r = cr; b = cb;
                            state = 2;
                        } else if (l < cr && cl < r && t < cb && ct < b) {
                            if (cl > l) l = cl;
                            if (ct > t) t = ct;
                            if (cr < r) r = cr;
                            if (cb < b) b = cb;
                        } else {
                            l = t = r = b = 0;
                            state = 2;
                        }
                    }
                }
                if (current.parentId == -1) break;
                current = store.node(current.parentId);
            }
            slot = slotFor(node.objectId, 5);
            vclipKey[slot] = node.objectId;
            vclipEpoch[slot] = cacheEpoch;
            vclipState[slot] = state;
            vclipL[slot] = l;
            vclipT[slot] = t;
            vclipR[slot] = r;
            vclipB[slot] = b;
        }
        if (vclipState[slot] == 1) return false;
        out.set(vclipL[slot], vclipT[slot], vclipR[slot], vclipB[slot]);
        return true;
    }

    public boolean isInside(SceneNode node, SceneNode ancestor) {
        if (node == null || ancestor == null) return false;
        SceneNode current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.objectId == ancestor.objectId) return true;
            if (current.parentId == -1) return false;
            current = store.node(current.parentId);
        }
        return false;
    }

    public boolean containsPoint(SceneNode node, float x, float y) {
        if (node == null) return false;
        int w = width(node);
        int h = height(node);
        return x >= originX(node) && x <= originX(node) + w
                && y >= originY(node) && y <= originY(node) + h;
    }

    public SceneNode nearestScrollableAncestor(SceneNode node, boolean vertical) {
        if (node == null) return null;
        SceneNode current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE
                    && (vertical ? current.scrollAxis == SceneSemantics.SCROLL_AXIS_VERTICAL
                            : current.scrollAxis == SceneSemantics.SCROLL_AXIS_HORIZONTAL)
                    && (vertical ? current.scrollRange[1] > 0
                            : current.scrollRange[0] > 0)) {
                return current;
            }
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        return null;
    }





    public int width(SceneNode node) {
        return Math.max(0, node.bounds[2] - node.bounds[0]);
    }

    public int height(SceneNode node) {
        return Math.max(0, node.bounds[3] - node.bounds[1]);
    }

    public int viewportOffsetX(SceneNode node) {
        return node == null ? 0 : viewport.offsetX(node.objectId);
    }

    public int viewportOffsetY(SceneNode node) {
        return node == null ? 0 : viewport.offsetY(node.objectId);
    }

    public float scaleX(SceneNode node) {
        return (float) Math.hypot(node.matrix[0], node.matrix[3]);
    }

    public float scaleY(SceneNode node) {
        return (float) Math.hypot(node.matrix[1], node.matrix[4]);
    }

    /** Android 12+ stretch overscroll scale inherited from scroll ancestors. */
    public float stretchScaleX(SceneNode node) {
        float scale = 1f;
        SceneNode current = node == null || node.parentId == -1
                ? null : store.node(node.parentId);
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
                float over = viewport.overscrollX(current.objectId);
                if (over != 0f) {
                    scale *= 1f + stretchFraction(over, Math.max(1, width(current)));
                }
            }
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        return scale;
    }

    public float stretchScaleY(SceneNode node) {
        float scale = 1f;
        SceneNode current = node == null || node.parentId == -1
                ? null : store.node(node.parentId);
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
                float over = viewport.overscrollY(current.objectId);
                if (over != 0f) {
                    scale *= 1f + stretchFraction(over, Math.max(1, height(current)));
                }
            }
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        return scale;
    }

    private static float stretchFraction(float overscroll, int viewportSize) {
        return Math.min(0.08f, Math.abs(overscroll) / Math.max(1f, viewportSize) * 0.05f);
    }

    public float rotationDegrees(SceneNode node) {
        return (float) Math.toDegrees(Math.atan2(node.matrix[3], node.matrix[0]));
    }

    /**
     * 祖先 View 的 rotation/scale 累积变换（AOSP transform 以 pivot 为中心，runtime-lib
     * 未提供自定义 pivot 时默认 view 中心）。返回 false 表示祖先链上无变换。
     * out 布局与 SceneNode.matrix 一致：[a, b, tx, c, d, ty]。
     */
    public boolean ancestorTransform(SceneNode node, float[] out) {
        if (node == null || node.parentId == -1 || out == null || out.length < 6) {
            return false;
        }
        float ba = 1f, bb = 0f, bc = 0f, bd = 1f, btx = 0f, bty = 0f;
        boolean any = false;
        SceneNode parent = store.node(node.parentId);
        for (int depth = 0; parent != null && depth < 128; depth++) {
            float a = parent.matrix[0];
            float b = parent.matrix[1];
            float c = parent.matrix[3];
            float d = parent.matrix[4];
            if (a != 1f || b != 0f || c != 0f || d != 1f) {
                float cx = originX(parent) + width(parent) * 0.5f;
                float cy = originY(parent) + height(parent) * 0.5f;
                float atx = cx - a * cx - b * cy;
                float aty = cy - c * cx - d * cy;
                float na = a * ba + b * bc;
                float nb = a * bb + b * bd;
                float nc = c * ba + d * bc;
                float nd = c * bb + d * bd;
                float ntx = a * btx + b * bty + atx;
                float nty = c * btx + d * bty + aty;
                ba = na;
                bb = nb;
                bc = nc;
                bd = nd;
                btx = ntx;
                bty = nty;
                any = true;
            }
            if (parent.parentId == -1) break;
            parent = store.node(parent.parentId);
        }
        if (!any) return false;
        out[0] = ba;
        out[1] = bb;
        out[2] = btx;
        out[3] = bc;
        out[4] = bd;
        out[5] = bty;
        return true;
    }
}