package com.dexvm.host.scene.model;

import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.IdentityHashMap;
import java.util.List;
import java.util.Map;

/** Derived host-side indexes for one committed SceneFrame. */
public final class SceneIndex {
    private final Map<Integer, SceneNode> nodesById = new HashMap<>();
    private final Map<Integer, List<SceneNode>> childrenByParent = new HashMap<>();
    private final Map<Integer, SceneLayer> layersById = new HashMap<>();
    private final Map<Integer, SceneResource> resourcesById = new HashMap<>();
    private final Map<Integer, SceneNode> nodesByGuestViewId = new HashMap<>();
    private final Map<Integer, List<SceneNode>> nodesByRole = new HashMap<>();
    private final Map<Integer, List<SceneNode>> nodesByPath = new HashMap<>();
    private final Map<Integer, Integer> treeOrder = new HashMap<>();
    private final Map<Integer, SceneLayer> modalFocusScopes = new HashMap<>();
    private List<SceneLayer> orderedLayers = Collections.emptyList();

    SceneIndex() {
    }

    SceneIndex(SceneFrame frame) {
        build(frame);
    }

    void build(SceneFrame frame) {
        nodesById.clear();
        childrenByParent.clear();
        layersById.clear();
        resourcesById.clear();
        nodesByGuestViewId.clear();
        nodesByRole.clear();
        nodesByPath.clear();
        treeOrder.clear();
        modalFocusScopes.clear();
        for (SceneNode node : frame.nodes) {
            nodesById.put(node.objectId, node);
            nodesByRole.computeIfAbsent(node.semanticRole, key -> new ArrayList<>())
                    .add(node);
            nodesByPath.computeIfAbsent(node.renderPath, key -> new ArrayList<>())
                    .add(node);
            if (node.guestViewId != -1) {
                nodesByGuestViewId.putIfAbsent(node.guestViewId, node);
            }
            if (node.parentId != -1) {
                childrenByParent.computeIfAbsent(node.parentId, key -> new ArrayList<>())
                        .add(node);
            }
        }
        for (List<SceneNode> children : childrenByParent.values()) {
            children.sort(Comparator.comparingInt(node -> node.childIndex));
        }
        List<SceneLayer> sortedLayers = new ArrayList<>(frame.layers);
        sortedLayers.sort(Comparator.comparingInt(layer -> layer.zOrder));
        orderedLayers = sortedLayers;
        for (SceneLayer layer : sortedLayers) {
            layersById.put(layer.layerId, layer);
            if (layer.modal && layer.focusScope != 0) {
                modalFocusScopes.putIfAbsent(layer.focusScope, layer);
            }
        }
        for (SceneResource resource : frame.resources.values()) {
            resourcesById.put(resource.resourceId, resource);
        }
        int order = 0;
        java.util.ArrayDeque<Integer> stack = new java.util.ArrayDeque<>();
        for (int i = sortedLayers.size() - 1; i >= 0; i--) {
            stack.push(sortedLayers.get(i).rootId);
        }
        while (!stack.isEmpty()) {
            int id = stack.pop();
            if (treeOrder.containsKey(id)) continue;
            SceneNode node = nodesById.get(id);
            if (node == null) continue;
            treeOrder.put(id, order++);
            List<SceneNode> children = childrenByParent.get(id);
            if (children != null) {
                for (int i = children.size() - 1; i >= 0; i--) {
                    stack.push(children.get(i).objectId);
                }
            }
        }
        for (SceneNode node : frame.nodes) {
            if (!treeOrder.containsKey(node.objectId)) {
                treeOrder.put(node.objectId, order++);
            }
        }
    }

    public SceneNode node(int objectId) {
        return nodesById.get(objectId);
    }

    public List<SceneNode> children(int objectId) {
        List<SceneNode> children = childrenByParent.get(objectId);
        return children == null ? Collections.emptyList() : children;
    }

    public SceneLayer layer(int layerId) {
        return layersById.get(layerId);
    }

    public List<SceneLayer> layers() {
        return orderedLayers;
    }

    public SceneResource resource(int resourceId) {
        return resourcesById.get(resourceId);
    }

    public SceneNode nodeByGuestViewId(int guestViewId) {
        return nodesByGuestViewId.get(guestViewId);
    }

    public List<SceneNode> nodesWithRole(int semanticRole) {
        List<SceneNode> nodes = nodesByRole.get(semanticRole);
        return nodes == null ? Collections.emptyList() : nodes;
    }

    public int treeOrder(int objectId) {
        Integer order = treeOrder.get(objectId);
        return order == null ? Integer.MAX_VALUE : order;
    }

    public List<SceneNode> nodesWithRenderPath(int renderPath) {
        List<SceneNode> nodes = nodesByPath.get(renderPath);
        return nodes == null ? Collections.emptyList() : nodes;
    }

    public SceneLayer modalFocusScope(int focusScope) {
        return modalFocusScopes.get(focusScope);
    }

    /**
     * Replace property-updated nodes in place while keeping all structural
     * indexes intact. Caller guarantees parentId/childIndex, semanticRole,
     * renderPath, guestViewId and layerId are unchanged.
     */
    void replaceNodes(List<SceneNode> oldNodes, List<SceneNode> newNodes) {
        if (oldNodes == null || newNodes == null || oldNodes.size() != newNodes.size()) {
            return;
        }
        IdentityHashMap<SceneNode, SceneNode> replacements = new IdentityHashMap<>();
        for (int i = 0; i < oldNodes.size(); i++) {
            replacements.put(oldNodes.get(i), newNodes.get(i));
        }
        if (replacements.isEmpty()) return;
        HashSet<Integer> roles = new HashSet<>();
        HashSet<Integer> paths = new HashSet<>();
        HashSet<Integer> parents = new HashSet<>();
        for (SceneNode node : newNodes) {
            roles.add(node.semanticRole);
            paths.add(node.renderPath);
            if (node.parentId != -1) parents.add(node.parentId);
        }
        for (int role : roles) replaceList(nodesByRole.get(role), replacements);
        for (int path : paths) replaceList(nodesByPath.get(path), replacements);
        for (int parent : parents) {
            replaceList(childrenByParent.get(parent), replacements);
        }
        for (int i = 0; i < newNodes.size(); i++) {
            SceneNode oldNode = oldNodes.get(i);
            SceneNode newNode = newNodes.get(i);
            nodesById.put(newNode.objectId, newNode);
            if (newNode.guestViewId != -1
                    && nodesByGuestViewId.get(newNode.guestViewId) == oldNode) {
                nodesByGuestViewId.put(newNode.guestViewId, newNode);
            }
        }
    }

    private static void replaceList(List<SceneNode> list,
                                    IdentityHashMap<SceneNode, SceneNode> replacements) {
        if (list == null) return;
        for (int i = 0; i < list.size(); i++) {
            SceneNode replacement = replacements.get(list.get(i));
            if (replacement != null) list.set(i, replacement);
        }
    }
}
