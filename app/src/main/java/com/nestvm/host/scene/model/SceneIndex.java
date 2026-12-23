package com.nestvm.host.scene.model;

import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.IdentityHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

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
    private final Map<Integer, Set<Integer>> nodeRefSources = new HashMap<>();
    private final Map<Integer, Set<Integer>> resourceRefSources = new HashMap<>();
    private List<SceneLayer> orderedLayers = Collections.emptyList();
    private boolean treeOrderDirty;
    private boolean treeComplete = true;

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
        nodeRefSources.clear();
        resourceRefSources.clear();
        for (SceneNode node : frame.nodes) {
            nodesById.put(node.objectId, node);
            addNodeRefs(node);
            addNodeResourceRefs(node);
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
        int order = fillTreeOrderFromLayers(sortedLayers);
        treeComplete = treeOrder.size() == frame.nodes.size();
        if (!treeComplete) {
            for (SceneNode node : frame.nodes) {
                if (!treeOrder.containsKey(node.objectId)) {
                    treeOrder.put(node.objectId, order++);
                }
            }
        }
        treeOrderDirty = false;
    }

    private int fillTreeOrderFromLayers(List<SceneLayer> layers) {
        treeOrder.clear();
        int order = 0;
        java.util.ArrayDeque<Integer> stack = new java.util.ArrayDeque<>();
        for (int i = layers.size() - 1; i >= 0; i--) {
            stack.push(layers.get(i).rootId);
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
        return order;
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

    /**
     * Rebuild only the layer maps after existing-layer upserts. Node index and
     * resource maps are untouched. Tree order is invalidated only when the
     * layer root traversal order changed.
     */
    void replaceLayers(List<SceneLayer> layers) {
        List<Integer> oldRoots = new ArrayList<>(orderedLayers.size());
        for (SceneLayer layer : orderedLayers) oldRoots.add(layer.rootId);
        List<SceneLayer> sorted = new ArrayList<>(layers);
        sorted.sort(Comparator.comparingInt(layer -> layer.zOrder));
        List<Integer> newRoots = new ArrayList<>(sorted.size());
        for (SceneLayer layer : sorted) newRoots.add(layer.rootId);
        boolean rootsChanged = !oldRoots.equals(newRoots);
        orderedLayers = sorted;
        layersById.clear();
        modalFocusScopes.clear();
        for (SceneLayer layer : sorted) {
            layersById.put(layer.layerId, layer);
            if (layer.modal && layer.focusScope != 0) {
                modalFocusScopes.putIfAbsent(layer.focusScope, layer);
            }
        }
        if (rootsChanged) treeOrderDirty = true;
    }

    public SceneResource resource(int resourceId) {
        return resourcesById.get(resourceId);
    }

    void replaceResources(Map<Integer, SceneResource> resources) {
        resourcesById.clear();
        for (SceneResource resource : resources.values()) {
            resourcesById.put(resource.resourceId, resource);
        }
    }

    public SceneNode nodeByGuestViewId(int guestViewId) {
        return nodesByGuestViewId.get(guestViewId);
    }

    public List<SceneNode> nodesWithRole(int semanticRole) {
        List<SceneNode> nodes = nodesByRole.get(semanticRole);
        return nodes == null ? Collections.emptyList() : nodes;
    }

    public int treeOrder(int objectId) {
        ensureTreeOrder();
        Integer order = treeOrder.get(objectId);
        return order == null ? Integer.MAX_VALUE : order;
    }

    private void ensureTreeOrder() {
        if (!treeOrderDirty) return;
        fillTreeOrderFromLayers(orderedLayers);
        treeOrderDirty = false;
    }

    /**
     * True when every base node was reachable from a layer root. Incremental
     * node-add patches are only allowed in that state so a later lazy tree
     * order pass can reach every existing and added node.
     */
    public boolean treeComplete() {
        return treeComplete;
    }

    /**
     * Add newly introduced nodes without rebuilding all structural indexes.
     * Callers must have validated parents/cycles/layers and that every added
     * node is attached to the existing layer-rooted tree. The tree-order map
     * is rebuilt lazily by the renderer when it next needs it.
     */
    void addNodes(List<SceneNode> added) {
        if (added == null || added.isEmpty()) return;
        HashSet<Integer> affectedParents = new HashSet<>();
        for (SceneNode node : added) {
            nodesById.put(node.objectId, node);
            addNodeRefs(node);
            addNodeResourceRefs(node);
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
                affectedParents.add(node.parentId);
            }
        }
        for (int parent : affectedParents) {
            List<SceneNode> children = childrenByParent.get(parent);
            if (children != null) {
                children.sort(Comparator.comparingInt(node -> node.childIndex));
            }
        }
        treeOrderDirty = true;
    }

    /**
     * Remove nodes without rebuilding all structural indexes. Callers have
     * already validated that removed nodes form complete subtrees, are not
     * layer roots, and have no remaining NodeRef sources outside the removed
     * or replaced node sets.
     */
    void removeNodes(List<SceneNode> removed) {
        if (removed == null || removed.isEmpty()) return;
        for (SceneNode node : removed) {
            removeNodeRefs(node);
            removeNodeResourceRefs(node);
            nodesById.remove(node.objectId);
            List<SceneNode> roles = nodesByRole.get(node.semanticRole);
            if (roles != null) roles.remove(node);
            List<SceneNode> paths = nodesByPath.get(node.renderPath);
            if (paths != null) paths.remove(node);
            if (node.guestViewId != -1
                    && nodesByGuestViewId.get(node.guestViewId) == node) {
                nodesByGuestViewId.remove(node.guestViewId);
            }
            if (node.parentId != -1) {
                List<SceneNode> siblings = childrenByParent.get(node.parentId);
                if (siblings != null) siblings.remove(node);
            }
            childrenByParent.remove(node.objectId);
        }
        treeOrderDirty = true;
    }

    Set<Integer> nodeRefSources(int targetId) {
        Set<Integer> sources = nodeRefSources.get(targetId);
        return sources == null ? Collections.emptySet() : sources;
    }

    Set<Integer> resourceRefSources(int resourceId) {
        Set<Integer> sources = resourceRefSources.get(resourceId);
        return sources == null ? Collections.emptySet() : sources;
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
            removeNodeRefs(oldNode);
            removeNodeResourceRefs(oldNode);
            addNodeRefs(newNode);
            addNodeResourceRefs(newNode);
            nodesById.put(newNode.objectId, newNode);
            if (newNode.guestViewId != -1
                    && nodesByGuestViewId.get(newNode.guestViewId) == oldNode) {
                nodesByGuestViewId.put(newNode.guestViewId, newNode);
            }
        }
    }

    /**
     * Replace existing nodes whose structural fields (parentId, childIndex,
     * semanticRole, renderPath or guestViewId) may have changed. Membership is
     * detached from every index and reattached, and only the touched parent
     * child lists are re-sorted. Tree order is recomputed lazily.
     */
    void replaceNodesWithStructure(List<SceneNode> oldNodes,
                                   List<SceneNode> newNodes) {
        if (oldNodes == null || newNodes == null
                || oldNodes.size() != newNodes.size()) {
            return;
        }
        if (oldNodes.isEmpty()) return;
        HashSet<Integer> affectedParents = new HashSet<>();
        for (SceneNode node : oldNodes) {
            removeNodeRefs(node);
            removeNodeResourceRefs(node);
            nodesById.remove(node.objectId);
            List<SceneNode> roles = nodesByRole.get(node.semanticRole);
            if (roles != null) roles.remove(node);
            List<SceneNode> paths = nodesByPath.get(node.renderPath);
            if (paths != null) paths.remove(node);
            if (node.guestViewId != -1
                    && nodesByGuestViewId.get(node.guestViewId) == node) {
                nodesByGuestViewId.remove(node.guestViewId);
            }
            if (node.parentId != -1) {
                List<SceneNode> siblings = childrenByParent.get(node.parentId);
                if (siblings != null) siblings.remove(node);
                affectedParents.add(node.parentId);
            }
        }
        for (SceneNode node : newNodes) {
            nodesById.put(node.objectId, node);
            addNodeRefs(node);
            addNodeResourceRefs(node);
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
                affectedParents.add(node.parentId);
            }
        }
        for (int parent : affectedParents) {
            List<SceneNode> children = childrenByParent.get(parent);
            if (children != null) {
                children.sort(Comparator.comparingInt(node -> node.childIndex));
            }
        }
        treeOrderDirty = true;
    }

    private static void replaceList(List<SceneNode> list,
                                    IdentityHashMap<SceneNode, SceneNode> replacements) {
        if (list == null) return;
        for (int i = 0; i < list.size(); i++) {
            SceneNode replacement = replacements.get(list.get(i));
            if (replacement != null) list.set(i, replacement);
        }
    }

    private void addNodeRefs(SceneNode node) {
        for (SceneTypedProperty property : node.typedProperties.values()) {
            if (property.type == SceneSemantics.PROPERTY_TYPE_NODE_REF) {
                nodeRefSources.computeIfAbsent(property.uint32Value(),
                                key -> new HashSet<>())
                        .add(node.objectId);
            }
        }
    }

    private void removeNodeRefs(SceneNode node) {
        for (SceneTypedProperty property : node.typedProperties.values()) {
            if (property.type != SceneSemantics.PROPERTY_TYPE_NODE_REF) continue;
            Set<Integer> sources = nodeRefSources.get(property.uint32Value());
            if (sources == null) continue;
            sources.remove(node.objectId);
            if (sources.isEmpty()) nodeRefSources.remove(property.uint32Value());
        }
    }

    private void addNodeResourceRefs(SceneNode node) {
        addResourceRef(node.drawResourceId, node.objectId);
        addResourceRef(node.imageResourceId, node.objectId);
        addResourceRef(node.textSpanResourceId, node.objectId);
        addResourceRef(node.backgroundResourceId, node.objectId);
        for (SceneTypedProperty property : node.typedProperties.values()) {
            if (property.type == SceneSemantics.PROPERTY_TYPE_RESOURCE_REF) {
                addResourceRef(property.uint32Value(), node.objectId);
            }
        }
    }

    private void removeNodeResourceRefs(SceneNode node) {
        removeResourceRef(node.drawResourceId, node.objectId);
        removeResourceRef(node.imageResourceId, node.objectId);
        removeResourceRef(node.textSpanResourceId, node.objectId);
        removeResourceRef(node.backgroundResourceId, node.objectId);
        for (SceneTypedProperty property : node.typedProperties.values()) {
            if (property.type == SceneSemantics.PROPERTY_TYPE_RESOURCE_REF) {
                removeResourceRef(property.uint32Value(), node.objectId);
            }
        }
    }

    private void addResourceRef(int resourceId, int nodeId) {
        if (resourceId == 0) return;
        resourceRefSources.computeIfAbsent(resourceId, key -> new HashSet<>())
                .add(nodeId);
    }

    private void removeResourceRef(int resourceId, int nodeId) {
        if (resourceId == 0) return;
        Set<Integer> sources = resourceRefSources.get(resourceId);
        if (sources == null) return;
        sources.remove(nodeId);
        if (sources.isEmpty()) resourceRefSources.remove(resourceId);
    }
}
