package com.nestvm.host.scene.geometry;

import android.graphics.Matrix;

import com.nestvm.host.scene.model.SceneLayer;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;

import java.util.List;

/** Hit testing on the Scene tree using the shared geometry. */
public final class SceneHitTester {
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
        return hitNode(root, new Matrix(), 0f, 0f, x, y);
    }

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
