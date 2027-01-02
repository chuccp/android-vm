package com.nestvm.host.scene.model;

import java.util.ArrayList;
import java.util.Collections;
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
    private final Map<Integer, Integer> nodePositions = new HashMap<>();
    private int fullValidationCount;
    private int fullIndexRebuildCount;
    private int revision;
    private int generation;
    private String lastError = "";
    private boolean lastPatchStale;

    public boolean wasStalePatch() {
        return lastPatchStale;
    }

    public SceneCommittedEvent commitFrame(SceneFrame candidate) {
        if (candidate == null) {
            lastError = "null scene frame";
            return null;
        }
        fullValidationCount++;
        String error = validate(candidate);
        if (error != null) {
            lastError = error;
            return null;
        }
        candidate.layers.sort(Comparator.comparingInt(layer -> layer.zOrder));
        if (frame != null && frame.revision > 0
                && candidate.revision <= frame.revision) {
            // 迟到的全量帧（重基请求与连续 patch 并发时旧全量后到）不能把已提交的
            // 新 revision 倒回去，否则后续 patch 的 base 与 frame 不再匹配。
            lastError = "";
            return new SceneCommittedEvent(frame.revision, generation, false,
                    frame, frame, new ArrayList<>(), false, true);
        }
        SceneFrame previous = frame;
        frame = candidate;
        index = new SceneIndex(candidate);
        fullIndexRebuildCount++;
        rebuildNodePositions(candidate);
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

    private SceneFrame newNextFrame(ScenePatch patch) {
        SceneFrame next = new SceneFrame();
        next.processId = patch.processId != 0 ? patch.processId : frame.processId;
        next.snapshotId = patch.snapshotId != 0 ? patch.snapshotId : frame.snapshotId;
        next.frameToken = patch.frameToken != 0 ? patch.frameToken : frame.frameToken;
        next.revision = patch.revision;
        next.viewportWidth = patch.viewportWidth;
        next.viewportHeight = patch.viewportHeight;
        return next;
    }

    public SceneCommittedEvent commitPatch(ScenePatch patch) {
        lastPatchStale = false;
        if (patch == null) {
            lastError = "null scene patch";
            return null;
        }
        if (frame == null) {
            lastError = "scene patch without baseline next=" + patch.revision;
            return null;
        }
        if (patch.baseRevision != frame.revision) {
            if (patch.revision <= frame.revision) {
                lastPatchStale = true;
                lastError = "scene patch stale base=" + patch.baseRevision
                        + " next=" + patch.revision + " frame=" + frame.revision;
            } else {
                lastError = "scene patch revision mismatch base=" + patch.baseRevision
                        + " next=" + patch.revision + " frame=" + frame.revision;
            }
            return null;
        }
        if (patch.processId != 0 && frame.processId != 0
                && patch.processId != frame.processId) {
            lastError = "scene patch process mismatch";
            return null;
        }
        if (!patch.layers.isEmpty() && patch.nodes.isEmpty()
                && patch.removedObjectIds.isEmpty()
                && patch.resources.isEmpty() && patch.releasedResourceIds.isEmpty()) {
            IncrementalAttempt layer = tryCommitLayerUpdates(patch);
            if (layer.status == IncrementalAttempt.COMMITTED) return layer.event;
            if (layer.status == IncrementalAttempt.REJECTED) return null;
        }
        if ((!patch.resources.isEmpty() || !patch.releasedResourceIds.isEmpty())
                && patch.nodes.isEmpty() && patch.removedObjectIds.isEmpty()
                && patch.layers.isEmpty()) {
            IncrementalAttempt resource = tryCommitResourceUpdates(patch);
            if (resource.status == IncrementalAttempt.COMMITTED) return resource.event;
            if (resource.status == IncrementalAttempt.REJECTED) return null;
        }
        if (patch.layers.isEmpty() && patch.resources.isEmpty()
                && patch.releasedResourceIds.isEmpty()) {
            boolean additions = false;
            boolean structuralChanges = false;
            for (SceneNode node : patch.nodes) {
                SceneNode old = index.node(node.objectId);
                if (old == null) additions = true;
                else if (!sameIndexStructure(old, node)) structuralChanges = true;
            }
            boolean removals = !patch.removedObjectIds.isEmpty();
            if (additions || removals || structuralChanges) {
                IncrementalAttempt incremental = null;
                if (removals && !additions && !structuralChanges) {
                    incremental = tryCommitNodeRemovals(patch);
                } else if (!removals && additions && !structuralChanges) {
                    incremental = tryCommitNodeAdditions(patch);
                } else if (!removals && !additions && structuralChanges) {
                    incremental = tryCommitNodeStructuralUpdates(patch);
                }
                if (incremental != null) {
                    if (incremental.status == IncrementalAttempt.COMMITTED) {
                        return incremental.event;
                    }
                    if (incremental.status == IncrementalAttempt.REJECTED) return null;
                }
                IncrementalAttempt delta = tryCommitNodeDelta(patch);
                if (delta.status == IncrementalAttempt.COMMITTED) return delta.event;
                if (delta.status == IncrementalAttempt.REJECTED) return null;
            }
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
        SceneFrame next = newNextFrame(patch);
        next.layers.addAll(frame.layers);
        next.nodes.addAll(frame.nodes);
        next.resources.putAll(frame.resources);
        if (!patch.removedObjectIds.isEmpty()) {
            Set<Integer> removed = new HashSet<>(patch.removedObjectIds);
            next.nodes.removeIf(node -> removed.contains(node.objectId));
        }
        Map<Integer, Integer> nodeIndex = null;
        if (!fast) {
            nodeIndex = new HashMap<>();
            for (int i = 0; i < next.nodes.size(); i++) {
                nodeIndex.put(next.nodes.get(i).objectId, i);
            }
        }
        for (SceneNode node : patch.nodes) {
            Integer at = fast ? nodePositions.get(node.objectId)
                    : nodeIndex.get(node.objectId);
            if (at == null) {
                if (fast) {
                    lastError = "scene node index out of sync";
                    return null;
                }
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
        if (!fast) fullValidationCount++;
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
            fullIndexRebuildCount++;
            rebuildNodePositions(next);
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
        return validateChangedNode(node, index, Collections.emptySet());
    }

    private static String validateChangedNode(SceneNode node, SceneIndex index,
                                              Set<Integer> extraNodeIds) {
        return validateChangedNode(node, index, extraNodeIds,
                Collections.emptySet());
    }

    private static String validateChangedNode(SceneNode node, SceneIndex index,
                                              Set<Integer> extraNodeIds,
                                              Set<Integer> removedNodeIds) {
        SceneLayer layer = index.layer(node.layerId);
        if (layer == null) return "scene node layer missing";
        if (node.windowId != 0 && layer.windowId != 0
                && node.windowId != layer.windowId) {
            return "scene node window mismatch";
        }
        if (node.parentId != -1 && index.node(node.parentId) == null
                && !extraNodeIds.contains(node.parentId)
                && !removedNodeIds.contains(node.parentId)) {
            return "scene node parent missing";
        }
        if (node.parentId != -1) {
            SceneNode parent = index.node(node.parentId);
            if (parent != null && node.windowId != 0 && parent.windowId != 0
                    && node.windowId != parent.windowId) {
                return "scene node parent window mismatch";
            }
        }
        if (node.parentId != -1 && removedNodeIds.contains(node.parentId)) {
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
                if (index.node(property.uint32Value()) == null
                        && !extraNodeIds.contains(property.uint32Value())
                        && !removedNodeIds.contains(property.uint32Value())) {
                    return "scene node reference missing";
                }
                if (removedNodeIds.contains(property.uint32Value())) {
                    return "scene node reference missing";
                }
            } else if (property.type
                    == SceneSemantics.PROPERTY_TYPE_RESOURCE_REF) {
                if (property.uint32Value() != 0
                        && index.resource(property.uint32Value()) == null) {
                    return "scene resource reference missing";
                }
            }
        }
        return null;
    }

    private static final class IncrementalAttempt {
        static final int NOT_APPLICABLE = 0;
        static final int COMMITTED = 1;
        static final int REJECTED = 2;
        final int status;
        final SceneCommittedEvent event;

        IncrementalAttempt(int status, SceneCommittedEvent event) {
            this.status = status;
            this.event = event;
        }
    }

    /**
     * Apply the common structural add change (new leaf/subtree nodes attached
     * to an already layer-rooted tree) without validating and rebuilding the
     * whole SceneIndex. Property updates to unchanged nodes may accompany the
     * additions. Removals use tryCommitNodeRemovals; layer/resource changes,
     * reparenting and child-index shifts fall through to the full path.
     */
    private IncrementalAttempt tryCommitNodeAdditions(ScenePatch patch) {
        if (patch.nodes.isEmpty()) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        List<SceneNode> added = new ArrayList<>();
        List<SceneNode> updates = new ArrayList<>();
        List<SceneNode> oldUpdates = new ArrayList<>();
        Map<Integer, SceneNode> addedById = new HashMap<>();
        Set<Integer> seen = new HashSet<>();
        for (SceneNode node : patch.nodes) {
            if (!seen.add(node.objectId)) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            SceneNode old = index.node(node.objectId);
            if (old == null) {
                added.add(node);
                addedById.put(node.objectId, node);
            } else {
                if (!sameIndexStructure(old, node)) {
                    return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
                }
                updates.add(node);
                oldUpdates.add(old);
            }
        }
        if (added.isEmpty()) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        if (!index.treeComplete()) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        if (frame.nodes.size() + added.size() > SceneSemantics.MAX_NODES) {
            lastError = "too many scene nodes";
            return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
        }
        for (SceneNode node : added) {
            if (node.parentId == -1) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            if (index.node(node.parentId) != null) {
                for (SceneNode sibling : index.children(node.parentId)) {
                    if (node.childIndex <= sibling.childIndex) {
                        return new IncrementalAttempt(
                                IncrementalAttempt.NOT_APPLICABLE, null);
                    }
                }
            }
        }
        Set<Integer> extraNodeIds = addedById.keySet();
        for (SceneNode node : added) {
            String error = validateChangedNode(node, index, extraNodeIds);
            if (error != null) {
                lastError = error;
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        Map<Integer, Integer> states = new HashMap<>();
        for (SceneNode node : added) {
            if (states.getOrDefault(node.objectId, 0) == 2) continue;
            List<Integer> path = new ArrayList<>();
            int current = node.objectId;
            while (current != -1 && addedById.containsKey(current)) {
                Integer state = states.get(current);
                if (state != null) {
                    if (state == 1) {
                        lastError = "scene node parent cycle";
                        return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
                    }
                    break;
                }
                states.put(current, 1);
                path.add(current);
                SceneNode current_node = addedById.get(current);
                current = current_node == null ? -1 : current_node.parentId;
            }
            for (int pathId : path) states.put(pathId, 2);
        }
        for (SceneNode node : updates) {
            String error = validateChangedNode(node, index, extraNodeIds);
            if (error != null) {
                lastError = error;
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        for (SceneNode node : updates) {
            if (!nodePositions.containsKey(node.objectId)) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
        }
        SceneFrame next = newNextFrame(patch);
        next.layers.addAll(frame.layers);
        next.nodes.addAll(frame.nodes);
        next.resources.putAll(frame.resources);
        for (int i = 0; i < updates.size(); i++) {
            int at = nodePositions.get(oldUpdates.get(i).objectId);
            next.nodes.set(at, updates.get(i));
        }
        for (SceneNode node : added) next.nodes.add(node);
        next.layers.sort(Comparator.comparingInt(layer -> layer.zOrder));
        SceneFrame previous = frame;
        index.addNodes(added);
        index.replaceNodes(oldUpdates, updates);
        frame = next;
        for (SceneNode node : added) {
            nodePositions.put(node.objectId, nodePositions.size());
        }
        revision = patch.revision;
        generation++;
        lastError = "";
        List<int[]> damage = new ArrayList<>(patch.damageRects);
        if (damage.isEmpty() && patch.damage[2] > patch.damage[0]
                && patch.damage[3] > patch.damage[1]) {
            damage.add(new int[] {patch.damage[0], patch.damage[1],
                    patch.damage[2], patch.damage[3]});
        }
        return new IncrementalAttempt(IncrementalAttempt.COMMITTED,
                new SceneCommittedEvent(revision, generation, false, frame,
                        previous, damage, false, false));
    }

    /**
     * Remove complete node subtrees without rebuilding the whole SceneIndex.
     * Layer roots, layer/resource changes and mixed add/remove patches fall
     * through to the full path. Incoming typed NodeRefs must come only from
     * nodes that are themselves removed or property-updated in this patch.
     */
    private IncrementalAttempt tryCommitNodeRemovals(ScenePatch patch) {
        if (patch.removedObjectIds.isEmpty()) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        Set<Integer> removedIds = new HashSet<>(patch.removedObjectIds);
        List<SceneNode> removedNodes = new ArrayList<>();
        for (Integer id : removedIds) {
            SceneNode old = index.node(id);
            if (old == null) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            removedNodes.add(old);
        }
        if (!index.treeComplete()) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        for (SceneLayer layer : index.layers()) {
            if (removedIds.contains(layer.rootId)) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
        }
        List<SceneNode> updates = new ArrayList<>();
        List<SceneNode> oldUpdates = new ArrayList<>();
        Map<Integer, SceneNode> updateById = new HashMap<>();
        Set<Integer> seen = new HashSet<>();
        for (SceneNode node : patch.nodes) {
            if (!seen.add(node.objectId)) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            SceneNode old = index.node(node.objectId);
            if (old == null || removedIds.contains(node.objectId)
                    || !sameIndexStructure(old, node)) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            updates.add(node);
            oldUpdates.add(old);
            updateById.put(node.objectId, node);
        }
        for (Integer id : removedIds) {
            for (SceneNode child : index.children(id)) {
                if (!removedIds.contains(child.objectId)) {
                    return new IncrementalAttempt(
                            IncrementalAttempt.NOT_APPLICABLE, null);
                }
            }
        }
        Set<Integer> updatedIds = updateById.keySet();
        for (Integer id : removedIds) {
            for (Integer source : index.nodeRefSources(id)) {
                if (!removedIds.contains(source)
                        && !updatedIds.contains(source)) {
                    lastError = "scene node reference missing";
                    return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
                }
            }
        }
        for (SceneNode node : updates) {
            String error = validateChangedNode(node, index,
                    Collections.emptySet(), removedIds);
            if (error != null) {
                lastError = error;
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        SceneFrame next = newNextFrame(patch);
        next.layers.addAll(frame.layers);
        next.resources.putAll(frame.resources);
        for (SceneNode old : frame.nodes) {
            if (removedIds.contains(old.objectId)) continue;
            SceneNode replacement = updateById.get(old.objectId);
            next.nodes.add(replacement != null ? replacement : old);
        }
        next.layers.sort(Comparator.comparingInt(layer -> layer.zOrder));
        SceneFrame previous = frame;
        index.removeNodes(removedNodes);
        index.replaceNodes(oldUpdates, updates);
        frame = next;
        rebuildNodePositions(next);
        revision = patch.revision;
        generation++;
        lastError = "";
        List<int[]> damage = new ArrayList<>(patch.damageRects);
        if (damage.isEmpty() && patch.damage[2] > patch.damage[0]
                && patch.damage[3] > patch.damage[1]) {
            damage.add(new int[] {patch.damage[0], patch.damage[1],
                    patch.damage[2], patch.damage[3]});
        }
        return new IncrementalAttempt(IncrementalAttempt.COMMITTED,
                new SceneCommittedEvent(revision, generation, false, frame,
                        previous, damage, false, false));
    }

    /**
     * Update existing nodes whose parent/childIndex or role/render-path
     * fields changed, without additions or removals. The old parent lists are
     * detached, the new lists are attached and sorted, and tree order is
     * marked lazy. Layer/resource changes and orphan-creating parent changes
     * still use the full path.
     */
    private IncrementalAttempt tryCommitNodeStructuralUpdates(ScenePatch patch) {
        if (!patch.removedObjectIds.isEmpty() || patch.nodes.isEmpty()) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        if (!index.treeComplete()) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        List<SceneNode> updates = new ArrayList<>();
        List<SceneNode> oldUpdates = new ArrayList<>();
        Map<Integer, SceneNode> newById = new HashMap<>();
        Set<Integer> seen = new HashSet<>();
        boolean structural = false;
        for (SceneNode node : patch.nodes) {
            if (!seen.add(node.objectId)) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            SceneNode old = index.node(node.objectId);
            if (old == null) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            if (old.layerId != node.layerId) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            if (old.parentId != -1 && node.parentId == -1) {
                // A newly created orphan is accepted by full validation but
                // would break the layer-rooted incremental invariant.
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            if (old.parentId != node.parentId
                    || old.childIndex != node.childIndex
                    || old.semanticRole != node.semanticRole
                    || old.renderPath != node.renderPath
                    || old.guestViewId != node.guestViewId) {
                structural = true;
            }
            updates.add(node);
            oldUpdates.add(old);
            newById.put(node.objectId, node);
        }
        if (!structural) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        for (SceneNode node : updates) {
            if (node.parentId != -1 && index.node(node.parentId) == null) {
                lastError = "scene node parent missing";
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
            if (node.parentId == node.objectId) {
                lastError = "scene node parent cycle";
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
            String error = validateChangedNode(node, index);
            if (error != null) {
                lastError = error;
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        for (SceneNode node : updates) {
            Set<Integer> path = new HashSet<>();
            int current = node.objectId;
            while (current != -1) {
                if (!path.add(current)) {
                    lastError = "scene node parent cycle";
                    return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
                }
                SceneNode next = newById.get(current);
                if (next == null) next = index.node(current);
                if (next == null) {
                    lastError = "scene node parent missing";
                    return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
                }
                current = next.parentId;
            }
        }
        for (SceneNode node : updates) {
            if (!nodePositions.containsKey(node.objectId)) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
        }
        SceneFrame next = newNextFrame(patch);
        next.layers.addAll(frame.layers);
        next.nodes.addAll(frame.nodes);
        next.resources.putAll(frame.resources);
        for (int i = 0; i < updates.size(); i++) {
            int at = nodePositions.get(oldUpdates.get(i).objectId);
            next.nodes.set(at, updates.get(i));
        }
        next.layers.sort(Comparator.comparingInt(layer -> layer.zOrder));
        SceneFrame previous = frame;
        index.replaceNodesWithStructure(oldUpdates, updates);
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
        return new IncrementalAttempt(IncrementalAttempt.COMMITTED,
                new SceneCommittedEvent(revision, generation, false, frame,
                        previous, damage, false, false));
    }

    /**
     * Combined node-only delta: additions, removals and structural updates may
     * appear in the same patch. Layers/resources are unchanged by the caller.
     * Unsupported shapes (unknown removals, orphan-creating roots, layerId
     * changes, duplicate patch ids) fall through to the full path.
     */
    private IncrementalAttempt tryCommitNodeDelta(ScenePatch patch) {
        if (!index.treeComplete()) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        Set<Integer> removedIds = new HashSet<>(patch.removedObjectIds);
        List<SceneNode> removedNodes = new ArrayList<>();
        for (Integer id : removedIds) {
            SceneNode old = index.node(id);
            if (old == null) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            for (SceneLayer layer : index.layers()) {
                if (layer.rootId == id) {
                    return new IncrementalAttempt(
                            IncrementalAttempt.NOT_APPLICABLE, null);
                }
            }
            removedNodes.add(old);
        }
        Map<Integer, SceneNode> patchById = new HashMap<>();
        Map<Integer, SceneNode> addedById = new HashMap<>();
        Map<Integer, SceneNode> updateById = new HashMap<>();
        List<SceneNode> added = new ArrayList<>();
        List<SceneNode> updates = new ArrayList<>();
        List<SceneNode> oldUpdates = new ArrayList<>();
        boolean structural = false;
        for (SceneNode node : patch.nodes) {
            if (removedIds.contains(node.objectId)) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            if (patchById.put(node.objectId, node) != null) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            SceneNode old = index.node(node.objectId);
            if (old == null) {
                if (node.parentId == -1) {
                    return new IncrementalAttempt(
                            IncrementalAttempt.NOT_APPLICABLE, null);
                }
                added.add(node);
                addedById.put(node.objectId, node);
            } else {
                if (old.layerId != node.layerId) {
                    return new IncrementalAttempt(
                            IncrementalAttempt.NOT_APPLICABLE, null);
                }
                if (old.parentId != -1 && node.parentId == -1) {
                    return new IncrementalAttempt(
                            IncrementalAttempt.NOT_APPLICABLE, null);
                }
                if (!sameIndexStructure(old, node)) structural = true;
                updates.add(node);
                oldUpdates.add(old);
                updateById.put(node.objectId, node);
            }
        }
        if (added.isEmpty() && removedIds.isEmpty() && !structural) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        if (frame.nodes.size() - removedIds.size() + added.size()
                > SceneSemantics.MAX_NODES) {
            lastError = "too many scene nodes";
            return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
        }
        for (Integer id : removedIds) {
            for (SceneNode child : index.children(id)) {
                if (!removedIds.contains(child.objectId)
                        && !updateById.containsKey(child.objectId)) {
                    lastError = "scene node parent missing";
                    return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
                }
            }
            for (Integer source : index.nodeRefSources(id)) {
                if (!removedIds.contains(source)
                        && !updateById.containsKey(source)) {
                    lastError = "scene node reference missing";
                    return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
                }
            }
        }
        for (SceneNode node : added) {
            if (node.parentId == -1) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            if (removedIds.contains(node.parentId)
                    || (!addedById.containsKey(node.parentId)
                    && index.node(node.parentId) == null)) {
                lastError = "scene node parent missing";
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        for (SceneNode node : updates) {
            if (node.parentId != -1
                    && (removedIds.contains(node.parentId)
                    || (!addedById.containsKey(node.parentId)
                    && index.node(node.parentId) == null))) {
                lastError = "scene node parent missing";
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        Set<Integer> extraIds = addedById.keySet();
        for (SceneNode node : added) {
            String error = validateChangedNode(node, index, extraIds, removedIds);
            if (error != null) {
                lastError = error;
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        for (SceneNode node : updates) {
            String error = validateChangedNode(node, index, extraIds, removedIds);
            if (error != null) {
                lastError = error;
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        for (SceneNode node : added) {
            if (!isParentChainAcyclic(node, patchById, index)) {
                lastError = "scene node parent cycle";
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        for (int i = 0; i < updates.size(); i++) {
            if (updates.get(i).parentId != oldUpdates.get(i).parentId
                    && !isParentChainAcyclic(updates.get(i), patchById, index)) {
                lastError = "scene node parent cycle";
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        SceneFrame next = newNextFrame(patch);
        next.layers.addAll(frame.layers);
        next.resources.putAll(frame.resources);
        for (SceneNode old : frame.nodes) {
            if (removedIds.contains(old.objectId)) continue;
            SceneNode replacement = patchById.get(old.objectId);
            next.nodes.add(replacement != null ? replacement : old);
        }
        for (SceneNode node : added) next.nodes.add(node);
        next.layers.sort(Comparator.comparingInt(layer -> layer.zOrder));
        SceneFrame previous = frame;
        index.removeNodes(removedNodes);
        if (!updates.isEmpty()) {
            if (structural) {
                index.replaceNodesWithStructure(oldUpdates, updates);
            } else {
                index.replaceNodes(oldUpdates, updates);
            }
        }
        index.addNodes(added);
        frame = next;
        rebuildNodePositions(next);
        revision = patch.revision;
        generation++;
        lastError = "";
        List<int[]> damage = new ArrayList<>(patch.damageRects);
        if (damage.isEmpty() && patch.damage[2] > patch.damage[0]
                && patch.damage[3] > patch.damage[1]) {
            damage.add(new int[] {patch.damage[0], patch.damage[1],
                    patch.damage[2], patch.damage[3]});
        }
        return new IncrementalAttempt(IncrementalAttempt.COMMITTED,
                new SceneCommittedEvent(revision, generation, false, frame,
                        previous, damage, false, false));
    }

    private static boolean isParentChainAcyclic(SceneNode start,
                                                Map<Integer, SceneNode> patchById,
                                                SceneIndex index) {
        Set<Integer> path = new HashSet<>();
        int current = start.objectId;
        while (current != -1) {
            if (!path.add(current)) return false;
            SceneNode next = patchById.get(current);
            if (next == null) next = index.node(current);
            if (next == null) return false;
            current = next.parentId;
        }
        return true;
    }

    /**
     * Update existing layers without touching node indexes. Patch protocol
     * layer removals arrive as FULL frames, so an existing layer must remain
     * present; adding a layer in a node-free patch would leave its root node
     * unverifiable and is left to the full path.
     */
    private IncrementalAttempt tryCommitLayerUpdates(ScenePatch patch) {
        if (patch.layers.isEmpty() || !patch.nodes.isEmpty()
                || !patch.removedObjectIds.isEmpty()
                || !patch.resources.isEmpty()
                || !patch.releasedResourceIds.isEmpty()) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        Map<Integer, SceneLayer> replacements = new HashMap<>();
        for (SceneLayer layer : patch.layers) {
            if (replacements.put(layer.layerId, layer) != null) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            SceneLayer old = index.layer(layer.layerId);
            if (old == null || old.rootId != layer.rootId) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            SceneNode root = index.node(layer.rootId);
            if (root == null || root.layerId != layer.layerId) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            if (layer.focusScope != 0 && index.layer(layer.focusScope) == null) {
                lastError = "scene focus scope missing";
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        SceneFrame next = newNextFrame(patch);
        next.nodes.addAll(frame.nodes);
        next.resources.putAll(frame.resources);
        List<SceneLayer> layers = new ArrayList<>(frame.layers.size());
        for (SceneLayer old : frame.layers) {
            SceneLayer replacement = replacements.get(old.layerId);
            layers.add(replacement != null ? replacement : old);
        }
        layers.sort(Comparator.comparingInt(layer -> layer.zOrder));
        next.layers.addAll(layers);
        SceneFrame previous = frame;
        index.replaceLayers(next.layers);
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
        return new IncrementalAttempt(IncrementalAttempt.COMMITTED,
                new SceneCommittedEvent(revision, generation, false, frame,
                        previous, damage, false, false));
    }

    /**
     * Upsert/release resources without validating and re-indexing every node.
     * Releases are checked against the maintained reverse reference index;
     * released ids re-added in the same patch remain valid.
     */
    private IncrementalAttempt tryCommitResourceUpdates(ScenePatch patch) {
        if ((patch.resources.isEmpty() && patch.releasedResourceIds.isEmpty())
                || !patch.nodes.isEmpty()
                || !patch.removedObjectIds.isEmpty()
                || !patch.layers.isEmpty()) {
            return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
        }
        Set<Integer> seen = new HashSet<>();
        Map<Integer, SceneResource> resources = new HashMap<>(frame.resources);
        for (Integer id : patch.releasedResourceIds) resources.remove(id);
        for (SceneResource resource : patch.resources) {
            if (!seen.add(resource.resourceId)) {
                return new IncrementalAttempt(IncrementalAttempt.NOT_APPLICABLE, null);
            }
            resources.put(resource.resourceId, resource);
        }
        for (Integer id : patch.releasedResourceIds) {
            if (!resources.containsKey(id)
                    && !index.resourceRefSources(id).isEmpty()) {
                lastError = "scene resource reference missing";
                return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
            }
        }
        if (resources.size() > SceneSemantics.MAX_RESOURCES) {
            lastError = "too many scene resources";
            return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
        }
        long totalBytes = 0;
        for (SceneResource resource : resources.values()) {
            if (resource.bytes != null) totalBytes += resource.bytesLength;
        }
        if (totalBytes > SceneSemantics.MAX_RESOURCE_BYTES) {
            lastError = "scene resources overflow";
            return new IncrementalAttempt(IncrementalAttempt.REJECTED, null);
        }
        SceneFrame next = newNextFrame(patch);
        next.nodes.addAll(frame.nodes);
        next.layers.addAll(frame.layers);
        next.resources.putAll(resources);
        SceneFrame previous = frame;
        index.replaceResources(resources);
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
        return new IncrementalAttempt(IncrementalAttempt.COMMITTED,
                new SceneCommittedEvent(revision, generation, false, frame,
                        previous, damage, false, false));
    }

    private void rebuildNodePositions(SceneFrame value) {
        nodePositions.clear();
        for (int i = 0; i < value.nodes.size(); i++) {
            nodePositions.put(value.nodes.get(i).objectId, i);
        }
    }

    public void clear() {
        frame = null;
        index = new SceneIndex();
        nodePositions.clear();
        fullValidationCount = 0;
        fullIndexRebuildCount = 0;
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

    public int fullValidationCount() {
        return fullValidationCount;
    }

    public int fullIndexRebuildCount() {
        return fullIndexRebuildCount;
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
            if (candidate.processId != 0 && layer.windowId == 0) {
                return "scene layer window missing";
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
            if (resource.bytes != null) totalResourceBytes += resource.bytesLength;
            if (candidate.processId != 0 && resource.processId != 0
                    && resource.processId != candidate.processId) {
                return "scene resource process mismatch";
            }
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
            SceneLayer layer = layers.get(node.layerId);
            if (layer == null) {
                return "scene node layer missing";
            }
            if (candidate.processId != 0) {
                if (node.processId != candidate.processId) {
                    return "scene node process mismatch";
                }
                if (node.windowId != layer.windowId) {
                    return "scene node window mismatch";
                }
            }
            if (node.parentId != -1 && !nodes.containsKey(node.parentId)) {
                return "scene node parent missing";
            }
            if (node.parentId != -1) {
                SceneNode parent = nodes.get(node.parentId);
                if (parent != null && node.windowId != 0 && parent.windowId != 0
                        && node.windowId != parent.windowId) {
                    return "scene node parent window mismatch";
                }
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
                    if (property.uint32Value() != 0
                            && !candidate.resources.containsKey(property.uint32Value())) {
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
