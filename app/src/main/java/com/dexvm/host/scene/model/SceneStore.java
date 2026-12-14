package com.dexvm.host.scene.model;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * The single host-side owner of the current Scene revision and indexes.
 * Full frames and patches are validated on temporary structures and then
 * committed atomically; a failed decode or validation keeps the old Scene.
 */
public final class SceneStore {
    private SceneFrame frame;
    private SceneIndex index = new SceneIndex();
    private int revision;
    private int generation;
    private String lastError = "";

    public SceneCommittedEvent commitFrame(SceneFrame candidate) {
        if (candidate == null) {
            lastError = "null scene frame";
            return null;
        }
        String error = validate(candidate);
        if (error != null) {
            lastError = error;
            return null;
        }
        candidate.layers.sort(Comparator.comparingInt(layer -> layer.zOrder));
        SceneFrame previous = frame;
        frame = candidate;
        index = new SceneIndex(candidate);
        revision = candidate.revision;
        generation++;
        lastError = "";
        List<int[]> damage = new ArrayList<>();
        damage.add(new int[] {0, 0,
                Math.max(0, candidate.viewportWidth),
                Math.max(0, candidate.viewportHeight)});
        return new SceneCommittedEvent(revision, generation, true, frame,
                previous, damage, false, false);
    }

    public SceneCommittedEvent commitPatch(ScenePatch patch) {
        if (patch == null) {
            lastError = "null scene patch";
            return null;
        }
        if (frame == null) {
            lastError = "scene patch without baseline";
            return null;
        }
        if (patch.baseRevision != frame.revision) {
            lastError = "scene patch revision mismatch";
            return null;
        }
        // Property-only patches are the common case (text/bounds/checked/scroll
        // updates). They cannot change node identity, parent/child structure,
        // layers or resource references, so validate just the changed nodes and
        // update the existing SceneIndex in place instead of re-scanning and
        // rebuilding the whole tree.
        boolean fast = patch.removedObjectIds.isEmpty()
                && patch.layers.isEmpty()
                && patch.resources.isEmpty()
                && patch.releasedResourceIds.isEmpty();
        List<SceneNode> fastOldNodes = new ArrayList<>();
        boolean stable = true;
        boolean identityStable = true;
        if (fast && !patch.nodes.isEmpty()) {
            Set<Integer> seen = new HashSet<>();
            for (SceneNode node : patch.nodes) {
                SceneNode old = index.node(node.objectId);
                if (old == null || !seen.add(node.objectId)
                        || !sameIndexStructure(old, node)) {
                    fast = false;
                    break;
                }
                String fastError = validateChangedNode(node, index);
                if (fastError != null) {
                    lastError = fastError;
                    return null;
                }
                if (old.renderPath != SceneSemantics.RENDER_PATH_CANVAS
                        && old.generation != node.generation) {
                    stable = false;
                }
                if (old.zOrder != node.zOrder || old.elevation != node.elevation) {
                    stable = false;
                }
                if (old.generation != node.generation) identityStable = false;
                fastOldNodes.add(old);
            }
            if (!fast) fastOldNodes.clear();
        }
        SceneFrame next = new SceneFrame();
        next.revision = patch.revision;
        next.viewportWidth = patch.viewportWidth;
        next.viewportHeight = patch.viewportHeight;
        next.layers.addAll(frame.layers);
        next.nodes.addAll(frame.nodes);
        next.resources.putAll(frame.resources);
        if (!patch.removedObjectIds.isEmpty()) {
            Set<Integer> removed = new HashSet<>(patch.removedObjectIds);
            next.nodes.removeIf(node -> removed.contains(node.objectId));
        }
        Map<Integer, Integer> nodeIndex = new HashMap<>();
        for (int i = 0; i < next.nodes.size(); i++) {
            nodeIndex.put(next.nodes.get(i).objectId, i);
        }
        for (SceneNode node : patch.nodes) {
            Integer at = nodeIndex.get(node.objectId);
            if (at == null) {
                nodeIndex.put(node.objectId, next.nodes.size());
                next.nodes.add(node);
            } else {
                next.nodes.set(at, node);
            }
        }
        Map<Integer, Integer> layerIndex = new HashMap<>();
        for (int i = 0; i < next.layers.size(); i++) {
            layerIndex.put(next.layers.get(i).layerId, i);
        }
        for (SceneLayer layer : patch.layers) {
            Integer at = layerIndex.get(layer.layerId);
            if (at == null) {
                layerIndex.put(layer.layerId, next.layers.size());
                next.layers.add(layer);
            } else {
                next.layers.set(at, layer);
            }
        }
        for (Integer id : patch.releasedResourceIds) next.resources.remove(id);
        for (SceneResource resource : patch.resources) {
            next.resources.put(resource.resourceId, resource);
        }
        String error = fast ? null : validate(next);
        if (error != null) {
            lastError = error;
            return null;
        }
        next.layers.sort(Comparator.comparingInt(layer -> layer.zOrder));
        SceneFrame previous = frame;
        if (fast) {
            index.replaceNodes(fastOldNodes, patch.nodes);
        } else {
            index = new SceneIndex(next);
        }
        frame = next;
        revision = patch.revision;
        generation++;
        lastError = "";
        List<int[]> damage = new ArrayList<>(patch.damageRects);
        if (damage.isEmpty() && patch.damage[2] > patch.damage[0]
                && patch.damage[3] > patch.damage[1]) {
            damage.add(new int[] {patch.damage[0], patch.damage[1],
                    patch.damage[2], patch.damage[3]});
        }
        return new SceneCommittedEvent(revision, generation, false, frame,
                previous, damage, fast && stable, fast && identityStable);
    }

    private static boolean sameIndexStructure(SceneNode old, SceneNode node) {
        return old != null && node != null
                && old.objectId == node.objectId
                && old.parentId == node.parentId
                && old.childIndex == node.childIndex
                && old.semanticRole == node.semanticRole
                && old.renderPath == node.renderPath
                && old.guestViewId == node.guestViewId
                && old.layerId == node.layerId;
    }

    private static String validateChangedNode(SceneNode node, SceneIndex index) {
        if (index.layer(node.layerId) == null) return "scene node layer missing";
        if (node.parentId != -1 && index.node(node.parentId) == null) {
            return "scene node parent missing";
        }
        if (node.parentId == node.objectId) return "scene node parent cycle";
        if (node.drawResourceId != 0 && index.resource(node.drawResourceId) == null) {
            return "scene node draw resource missing";
        }
        if (node.imageResourceId != 0 && index.resource(node.imageResourceId) == null) {
            return "scene node image resource missing";
        }
        if (node.textSpanResourceId != 0
                && index.resource(node.textSpanResourceId) == null) {
            return "scene node text resource missing";
        }
        if (node.backgroundResourceId != 0
                && index.resource(node.backgroundResourceId) == null) {
            return "scene node background resource missing";
        }
        Set<Integer> propertyKeys = new HashSet<>();
        for (SceneTypedProperty property : node.typedProperties.values()) {
            if (!propertyKeys.add(property.key)) {
                return "duplicate scene property key";
            }
            int fixedLength = fixedPropertyLength(property.type);
            if (fixedLength < 0) return "bad scene property type";
            if (property.payload.length > SceneSemantics.MAX_PROPERTY_BYTES) {
                return "scene property overflow";
            }
            if (fixedLength > 0 && property.payload.length != fixedLength) {
                return "bad scene property length";
            }
            if ((property.key == SceneSemantics.PROPERTY_KEY_PLATFORM_WIDGET
                    || property.key == SceneSemantics.PROPERTY_KEY_OVERLAY_TOKEN)
                    && property.type != SceneSemantics.PROPERTY_TYPE_U32) {
                return "scene property type mismatch";
            }
            if (property.type == SceneSemantics.PROPERTY_TYPE_NODE_REF) {
                if (index.node(property.uint32Value()) == null) {
                    return "scene node reference missing";
                }
            } else if (property.type
                    == SceneSemantics.PROPERTY_TYPE_RESOURCE_REF) {
                if (index.resource(property.uint32Value()) == null) {
                    return "scene resource reference missing";
                }
            }
        }
        return null;
    }

    public void clear() {
        frame = null;
        index = new SceneIndex();
        revision = 0;
        generation++;
        lastError = "";
    }

    public SceneFrame frame() {
        return frame;
    }

    public SceneIndex index() {
        return index;
    }

    public int revision() {
        return revision;
    }

    public int generation() {
        return generation;
    }

    public String lastError() {
        return lastError;
    }

    public SceneNode node(int objectId) {
        return index.node(objectId);
    }

    public List<SceneNode> children(int objectId) {
        return index.children(objectId);
    }

    public List<SceneNode> nodes() {
        return frame == null ? new ArrayList<>() : new ArrayList<>(frame.nodes);
    }

    public List<SceneLayer> layers() {
        return index.layers();
    }

    public SceneNode nodeByGuestViewId(int guestViewId) {
        return index.nodeByGuestViewId(guestViewId);
    }

    public List<SceneNode> scrollables() {
        return index.nodesWithRole(SceneSemantics.SCENE_ROLE_SCROLLABLE);
    }

    public SceneLayer modalFocusScope(int focusScope) {
        return index.modalFocusScope(focusScope);
    }

    private static String validate(SceneFrame candidate) {
        if (candidate.layers.size() > SceneSemantics.MAX_LAYERS) {
            return "too many scene layers";
        }
        if (candidate.nodes.size() > SceneSemantics.MAX_NODES) {
            return "too many scene nodes";
        }
        if (candidate.resources.size() > SceneSemantics.MAX_RESOURCES) {
            return "too many scene resources";
        }
        Map<Integer, SceneLayer> layers = new HashMap<>();
        for (SceneLayer layer : candidate.layers) {
            if (layers.put(layer.layerId, layer) != null) {
                return "duplicate scene layer id";
            }
        }
        Map<Integer, SceneNode> nodes = new HashMap<>();
        for (SceneNode node : candidate.nodes) {
            if (nodes.put(node.objectId, node) != null) {
                return "duplicate scene node id";
            }
        }
        long totalResourceBytes = 0;
        for (SceneResource resource : candidate.resources.values()) {
            if (resource.bytes != null) totalResourceBytes += resource.bytes.length;
        }
        if (totalResourceBytes > SceneSemantics.MAX_RESOURCE_BYTES) {
            return "scene resources overflow";
        }
        for (SceneLayer layer : candidate.layers) {
            SceneNode root = nodes.get(layer.rootId);
            if (root == null) return "scene layer root missing";
            if (root.layerId != layer.layerId) return "scene layer root mismatch";
            if (layer.focusScope != 0 && !layers.containsKey(layer.focusScope)) {
                return "scene focus scope missing";
            }
        }
        for (SceneNode node : candidate.nodes) {
            if (!layers.containsKey(node.layerId)) {
                return "scene node layer missing";
            }
            if (node.parentId != -1 && !nodes.containsKey(node.parentId)) {
                return "scene node parent missing";
            }
            if (node.parentId == node.objectId) {
                return "scene node parent cycle";
            }
            if (node.drawResourceId != 0
                    && !candidate.resources.containsKey(node.drawResourceId)) {
                return "scene node draw resource missing";
            }
            if (node.imageResourceId != 0
                    && !candidate.resources.containsKey(node.imageResourceId)) {
                return "scene node image resource missing";
            }
            if (node.textSpanResourceId != 0
                    && !candidate.resources.containsKey(node.textSpanResourceId)) {
                return "scene node text resource missing";
            }
            if (node.backgroundResourceId != 0
                    && !candidate.resources.containsKey(node.backgroundResourceId)) {
                return "scene node background resource missing";
            }
            Set<Integer> propertyKeys = new HashSet<>();
            for (SceneTypedProperty property : node.typedProperties.values()) {
                if (!propertyKeys.add(property.key)) {
                    return "duplicate scene property key";
                }
                int fixedLength = fixedPropertyLength(property.type);
                if (fixedLength < 0) return "bad scene property type";
                if (property.payload.length > SceneSemantics.MAX_PROPERTY_BYTES) {
                    return "scene property overflow";
                }
                if (fixedLength > 0 && property.payload.length != fixedLength) {
                    return "bad scene property length";
                }
                if (property.key == SceneSemantics.PROPERTY_KEY_PLATFORM_WIDGET
                        && property.type != SceneSemantics.PROPERTY_TYPE_U32) {
                    return "scene property type mismatch";
                }
                if (property.type == SceneSemantics.PROPERTY_TYPE_NODE_REF) {
                    if (!nodes.containsKey(property.uint32Value())) {
                        return "scene node reference missing";
                    }
                } else if (property.type
                        == SceneSemantics.PROPERTY_TYPE_RESOURCE_REF) {
                    if (!candidate.resources.containsKey(property.uint32Value())) {
                        return "scene resource reference missing";
                    }
                }
            }
        }
        Map<Integer, Integer> state = new HashMap<>();
        for (SceneNode node : candidate.nodes) {
            int current = node.objectId;
            List<Integer> stack = new ArrayList<>();
            while (current != -1) {
                Integer known = state.get(current);
                if (known != null) {
                    if (known == 1) return "scene node parent cycle";
                    break;
                }
                state.put(current, 1);
                stack.add(current);
                SceneNode current_node = nodes.get(current);
                if (current_node == null) return "scene node parent missing";
                current = current_node.parentId;
            }
            for (Integer id : stack) state.put(id, 2);
        }
        return null;
    }

    private static int fixedPropertyLength(int type) {
        switch (type) {
            case SceneSemantics.PROPERTY_TYPE_BOOL: return 1;
            case SceneSemantics.PROPERTY_TYPE_I32:
            case SceneSemantics.PROPERTY_TYPE_U32:
            case SceneSemantics.PROPERTY_TYPE_F32:
            case SceneSemantics.PROPERTY_TYPE_COLOR_ARGB:
            case SceneSemantics.PROPERTY_TYPE_NODE_REF:
            case SceneSemantics.PROPERTY_TYPE_RESOURCE_REF:
                return 4;
            case SceneSemantics.PROPERTY_TYPE_RECT_I32: return 16;
            case SceneSemantics.PROPERTY_TYPE_POINT_I32: return 8;
            case SceneSemantics.PROPERTY_TYPE_STRING_UTF8:
            case SceneSemantics.PROPERTY_TYPE_BYTES:
                return 0;
            default:
                return -1;
        }
    }

    public static String describeNode(SceneNode node) {
        if (node == null) return "null";
        return "objectId=" + node.objectId
                + " role=" + SceneSemantics.semanticRoleName(node.semanticRole)
                + " path=" + SceneSemantics.renderPathName(node.renderPath);
    }
}
