package com.nestvm.host.scene.geometry;

import android.graphics.Matrix;

import com.nestvm.host.scene.model.SceneLayer;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;

import java.util.List;

/**
 * Hit testing on the Scene tree using the shared geometry.
 *
 * <p>Android touch dispatch walks children from top to bottom and only stops at a child whose
 * {@code dispatchTouchEvent} actually consumes the gesture. A transparent, non-interactive
 * container laid out above real content (for example NetEase's empty full-screen
 * {@code id/rn_status} FrameLayout) therefore lets touches pass through. We mirror that here by
 * preferring the first touch-receiving node and only falling back to the geometrically topmost
 * node when the whole layer contains no interactive target.</p>
 */
public final class SceneHitTester {
    /** 命中测试调试日志开关：setprop log.tag.NestVmImeDbg DEBUG 打开，默认关闭。 */
    private static final boolean IME_DBG =
            android.util.Log.isLoggable("NestVmImeDbg", android.util.Log.DEBUG);

    private final SceneStore store;
    private final SceneGeometry geometry;

    public SceneHitTester(SceneStore store, SceneGeometry geometry) {
        this.store = store;
        this.geometry = geometry;
    }

    public SceneNode hitTest(float x, float y) {
        List<SceneLayer> layers = store.index().layers();
        for (int i = layers.size() - 1; i >= 0; i--) {
            SceneNode hit = hitTestInLayer(layers.get(i), x, y);
            if (hit != null) return hit;
        }
        return null;
    }

    public SceneNode hitTestInLayer(SceneLayer layer, float x, float y) {
        if (layer == null) return null;
        SceneNode root = store.node(layer.rootId);
        if (root == null) return null;
        SceneNode interactive = hitTouchTarget(
                root, new Matrix(), 0f, 0f, x, y);
        if (interactive != null) return interactive;
        return hitNode(root, new Matrix(), 0f, 0f, x, y);
    }

    /** Mirrors Android's child-first dispatch: return the topmost node that would consume touch. */
    private SceneNode hitTouchTarget(SceneNode node, Matrix parentMatrix,
                                     float parentScrollX, float parentScrollY,
                                     float x, float y) {
        if (!geometry.isEffectivelyVisible(node)) return null;
        Matrix matrix = new Matrix(parentMatrix);
        matrix.postConcat(toMatrix(node.matrix));
        matrix.postTranslate(node.bounds[0] - parentScrollX,
                node.bounds[1] - parentScrollY);
        Matrix inverse = new Matrix();
        if (!matrix.invert(inverse)) return null;
        float[] point = {x, y};
        inverse.mapPoints(point);
        final int width = Math.max(0, node.bounds[2] - node.bounds[0]);
        final int height = Math.max(0, node.bounds[3] - node.bounds[1]);
        boolean inBounds = !(point[0] < 0 || point[1] < 0 || point[0] >= width || point[1] >= height);
        if (IME_DBG && node.className != null && node.className.contains("Edit")) {
            android.util.Log.i("NestVmImeDbg", "hitT node=" + node.objectId
                    + " cls=" + node.className + " flags=" + node.flags
                    + " role=" + node.semanticRole + " rp=" + node.renderPath
                    + " in=" + inBounds + " child=" + store.children(node.objectId).size()
                    + " accept=" + acceptsTouch(node) + " local=" + point[0] + "," + point[1]
                    + " wh=" + width + "x" + height);
        }
        if (!inBounds) {
            return null;
        }
        List<SceneNode> children = store.children(node.objectId);
        float childScrollX = 0f;
        float childScrollY = 0f;
        if (node.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
            childScrollX = geometry.viewportOffsetX(node);
            childScrollY = geometry.viewportOffsetY(node);
        }
        for (int i = children.size() - 1; i >= 0; i--) {
            SceneNode hit = hitTouchTarget(children.get(i), matrix, childScrollX,
                    childScrollY, x, y);
            if (hit != null) return hit;
        }
        return acceptsTouch(node) ? node : null;
    }

    /** A node consumes touch when it can handle the gesture itself (click/focus/edit/scroll/plugin). */
    private static boolean acceptsTouch(SceneNode node) {
        if (node == null) return false;
        if (node.isClickable() || node.isLongClickable() || node.isFocusable()
                || node.isEditable() || node.navIcon) {
            return true;
        }
        if (node.renderPath == SceneSemantics.RENDER_PATH_PLUGIN) return true;
        switch (node.semanticRole) {
            case SceneSemantics.SCENE_ROLE_SCROLLABLE:
            case SceneSemantics.SCENE_ROLE_COLLECTION:
            case SceneSemantics.SCENE_ROLE_DRAWER:
            case SceneSemantics.SCENE_ROLE_RANGE:
            case SceneSemantics.SCENE_ROLE_MEDIA:
            case SceneSemantics.SCENE_ROLE_SURFACE:
            case SceneSemantics.SCENE_ROLE_WEB_CONTENT:
                return true;
            default:
                return false;
        }
    }

    /** Geometrically topmost leaf/container fallback when nothing in the layer consumes touch. */
    private SceneNode hitNode(SceneNode node, Matrix parentMatrix,
                              float parentScrollX, float parentScrollY,
                              float x, float y) {
        if (!geometry.isEffectivelyVisible(node)) return null;
        Matrix matrix = new Matrix(parentMatrix);
        matrix.postConcat(toMatrix(node.matrix));
        matrix.postTranslate(node.bounds[0] - parentScrollX,
                node.bounds[1] - parentScrollY);
        Matrix inverse = new Matrix();
        if (!matrix.invert(inverse)) return null;
        float[] point = {x, y};
        inverse.mapPoints(point);
        final int width = Math.max(0, node.bounds[2] - node.bounds[0]);
        final int height = Math.max(0, node.bounds[3] - node.bounds[1]);
        if (point[0] < 0 || point[1] < 0 || point[0] >= width || point[1] >= height) {
            return null;
        }
        List<SceneNode> children = store.children(node.objectId);
        float childScrollX = 0f;
        float childScrollY = 0f;
        if (node.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
            childScrollX = geometry.viewportOffsetX(node);
            childScrollY = geometry.viewportOffsetY(node);
        }
        for (int i = children.size() - 1; i >= 0; i--) {
            SceneNode hit = hitNode(children.get(i), matrix, childScrollX,
                    childScrollY, x, y);
            if (hit != null) return hit;
        }
        return node;
    }

    private static Matrix toMatrix(float[] values) {
        Matrix matrix = new Matrix();
        matrix.setValues(new float[] {
                values[0], values[1], values[2],
                values[3], values[4], values[5],
                0f, 0f, 1f
        });
        return matrix;
    }

}
