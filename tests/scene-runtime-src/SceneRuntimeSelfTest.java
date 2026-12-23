import com.nestvm.host.scene.codec.SceneCodec;
import com.nestvm.host.scene.codec.SceneWriter;
import com.nestvm.host.scene.model.SceneCommittedEvent;
import com.nestvm.host.scene.model.SceneFrame;
import com.nestvm.host.scene.model.SceneIndex;
import com.nestvm.host.scene.model.SceneLayer;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.ScenePatch;
import com.nestvm.host.scene.model.SceneResource;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;
import com.nestvm.host.scene.model.SceneTypedProperty;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

public final class SceneRuntimeSelfTest {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static SceneFrame buildFrame() {
        SceneFrame frame = new SceneFrame();
        frame.processId = 7;
        frame.snapshotId = 77L;
        frame.frameToken = 777L;
        frame.revision = 7;
        frame.viewportWidth = 720;
        frame.viewportHeight = 1280;

        SceneLayer layer = new SceneLayer();
        layer.layerId = 11;
        layer.windowId = 11;
        layer.rootId = 101;
        layer.kind = SceneSemantics.LAYER_DIALOG;
        layer.zOrder = 2;
        layer.modal = true;
        layer.dimColor = 0xFF000000;
        layer.dimAlpha = 0.5f;
        layer.focusScope = 0;
        layer.outsideTapPolicy = SceneSemantics.TAP_POLICY_NONE;
        layer.rootCardBounds[2] = 300;
        layer.rootCardBounds[3] = 400;
        layer.visible = true;
        layer.transitionProgress = 0.75f;
        frame.layers.add(layer);

        SceneResource resource = new SceneResource();
        resource.processId = 7;
        resource.resourceId = 201;
        resource.generation = 3;
        resource.contentHash = 0x1122334455667788L;
        resource.dimensions[0] = 10;
        resource.dimensions[1] = 20;
        resource.density = 2.5f;
        resource.colorSpace = 3;
        resource.kind = 1;
        resource.bytes = new byte[] {1, 2, 3, 4};
        frame.resources.put(resource.resourceId, resource);

        SceneNode root = new SceneNode();
        root.processId = 7;
        root.windowId = 11;
        root.objectId = 101;
        root.generation = 1;
        root.layerId = 11;
        root.kind = SceneSemantics.NODE_GROUP;
        root.contentKind = SceneSemantics.CONTENT_GROUP;
        root.bounds[2] = 720;
        root.bounds[3] = 1280;
        root.renderPath = SceneSemantics.RENDER_PATH_CANVAS;
        root.semanticRole = SceneSemantics.SCENE_ROLE_DIALOG_ROOT;
        root.visualTraits = SceneSemantics.TRAIT_HAS_TEXT;
        root.scrollAxis = SceneSemantics.SCROLL_AXIS_VERTICAL;
        root.scrollState = SceneSemantics.SCROLL_STATE_DRAGGING;
        root.viewportOwner = SceneSemantics.VIEWPORT_OWNER_GUEST_VIEW;
        root.scrollViewport[0] = 720;
        root.scrollViewport[1] = 1280;
        root.scrollContent[0] = 720;
        root.scrollContent[1] = 2400;
        root.scrollOffset[1] = 120;
        root.scrollRange[1] = 1120;
        root.drawerSide = SceneSemantics.DRAWER_SIDE_START;
        root.drawerOpen = true;
        root.drawerProgress = 0.5f;
        root.drawerScrimAlpha = 0.6f;
        root.drawerScrimColor = 0xFF000000;
        root.visualTraits |= SceneSemantics.TRAIT_HAS_IMAGE;
        root.typedProperties.put(SceneSemantics.PROPERTY_KEY_PLATFORM_WIDGET,
                new SceneTypedProperty(SceneSemantics.PROPERTY_KEY_PLATFORM_WIDGET,
                        SceneSemantics.PROPERTY_TYPE_U32, new byte[] {5, 0, 0, 0}));
        root.typedProperties.put(SceneSemantics.PROPERTY_KEY_OVERLAY_TOKEN,
                new SceneTypedProperty(SceneSemantics.PROPERTY_KEY_OVERLAY_TOKEN,
                        SceneSemantics.PROPERTY_TYPE_U32,
                        new byte[] {0x34, 0x12, 0x00, 0x00}));
        frame.nodes.add(root);

        SceneNode label = new SceneNode();
        label.processId = 7;
        label.windowId = 11;
        label.objectId = 102;
        label.guestViewId = 77;
        label.generation = 1;
        label.layerId = 11;
        label.parentId = 101;
        label.childIndex = 0;
        label.kind = SceneSemantics.NODE_TEXT;
        label.contentKind = SceneSemantics.CONTENT_TEXT;
        label.bounds[2] = 300;
        label.bounds[3] = 80;
        label.text = "hello scene";
        label.textSize = 32f;
        label.textColor = 0xFF112233;
        label.renderPath = SceneSemantics.RENDER_PATH_CANVAS;
        label.semanticRole = SceneSemantics.SCENE_ROLE_TEXT_DISPLAY;
        label.drawResourceId = 201;
        label.accessibilityRole = SceneSemantics.ROLE_RATING_BAR;
        label.accessibilityRangeType = SceneSemantics.RANGE_FLOAT;
        label.accessibilityRangeMax = 5f;
        label.accessibilityRangeCurrent = 3.5f;
        label.accessibilityCollectionRows = 3;
        label.accessibilityCollectionColumns = 2;
        frame.nodes.add(label);
        return frame;
    }

    public static void main(String[] args) {
        SceneFrame frame = buildFrame();
        byte[] full = SceneWriter.serializeFrame(frame);
        check(full.length > 19, "serialized frame length");
        check(full[0] == 'S' && full[1] == 'C' && full[2] == 'N' && full[3] == '1',
                "scene magic");
        check((full[4] & 0xFF) == SceneSemantics.VERSION && full[5] == 0,
                "scene version 11");
        check((full[6] & 0xFF) == 1, "full frame kind");

        SceneFrame parsed = SceneCodec.decodeFrame(full);
        check(parsed != null, "decode full frame: " + SceneCodec.lastError());
        check(parsed.revision == 7, "revision");
        check(parsed.processId == 7 && parsed.snapshotId == 77L
                && parsed.frameToken == 777L, "frame identity");
        check(parsed.layers.size() == 1, "layer count");
        SceneLayer layer = parsed.layers.get(0);
        check(layer.windowId == 11, "layer window identity");
        check(layer.modal, "layer modal");
        check(layer.dimAlpha == 0.5f, "layer dim alpha");
        check(layer.rootCardBounds[3] == 400, "layer card bounds");
        check(layer.transitionProgress == 0.75f, "layer transition");
        check(parsed.nodes.size() == 2, "node count");
        SceneNode root = parsed.nodes.get(0);
        check(root.processId == 7 && root.windowId == 11
                && root.contentKind == SceneSemantics.CONTENT_GROUP,
                "node identity");
        check(root.overlayToken() == 0x1234, "overlay token property");
        check(root.semanticRole == SceneSemantics.SCENE_ROLE_DIALOG_ROOT,
                "semantic role");
        check(root.scrollRange[1] == 1120, "scroll range");
        check(root.drawerOpen && root.drawerProgress == 0.5f, "drawer semantics");
        check(root.platformWidget() == 5, "typed property");
        check(root.visualTraits == (SceneSemantics.TRAIT_HAS_TEXT
                | SceneSemantics.TRAIT_HAS_IMAGE), "visual traits");
        SceneNode label = parsed.nodes.get(1);
        check("hello scene".equals(label.text), "text");
        check(label.accessibilityRangeCurrent == 3.5f, "range");
        check(label.drawResourceId == 201, "resource ref");
        SceneResource parsedResource = parsed.resources.get(201);
        check(parsedResource.bytes.length == 4, "resource bytes");
        check(parsedResource.processId == 7
                && parsedResource.contentHash == 0x1122334455667788L
                && parsedResource.dimensions[0] == 10
                && parsedResource.dimensions[1] == 20
                && parsedResource.density == 2.5f
                && parsedResource.colorSpace == 3,
                "resource identity");

        // Patch round-trip.
        ScenePatch patch = new ScenePatch();
        patch.processId = 7;
        patch.snapshotId = 88L;
        patch.frameToken = 888L;
        patch.baseRevision = 7;
        patch.revision = 8;
        patch.viewportWidth = 720;
        patch.viewportHeight = 1280;
        patch.damage[0] = 10;
        patch.damage[1] = 20;
        patch.damage[2] = 300;
        patch.damage[3] = 400;
        patch.damageRects.add(new int[] {10, 20, 300, 400});
        patch.layers.add(parsed.layers.get(0));
        SceneNode changed = parsed.nodes.get(1);
        SceneNode patched = buildFrame().nodes.get(1);
        patched.text = "scene-patch";
        patched.generation = 2;
        patch.nodes.add(patched);
        patch.removedObjectIds.add(999);
        patch.releasedResourceIds.add(998);
        SceneResource newResource = new SceneResource();
        newResource.processId = 7;
        newResource.resourceId = 202;
        newResource.generation = 1;
        newResource.kind = 1;
        newResource.bytes = new byte[] {9};
        patch.resources.add(newResource);
        byte[] patchBytes = SceneWriter.serializePatch(patch);
        check((patchBytes[6] & 0xFF) == 2, "patch kind");
        ScenePatch decodedPatch = SceneCodec.decodePatch(patchBytes);
        check(decodedPatch != null, "decode patch: " + SceneCodec.lastError());
        check(decodedPatch.baseRevision == 7 && decodedPatch.revision == 8,
                "patch revision");
        check(decodedPatch.processId == 7 && decodedPatch.snapshotId == 88L
                && decodedPatch.frameToken == 888L, "patch identity");
        check(decodedPatch.nodes.size() == 1
                && "scene-patch".equals(decodedPatch.nodes.get(0).text),
                "patch node");
        check(decodedPatch.damageRects.size() == 1, "patch damage");

        // Version / truncation failures.
        byte[] badVersion = Arrays.copyOf(full, full.length);
        badVersion[4] = 9;
        check(SceneCodec.decodeFrame(badVersion) == null, "version rejected");
        check(SceneCodec.decodeFrame(Arrays.copyOf(full, full.length - 1)) == null,
                "truncation rejected");

        // Unknown property is skipped, known property type mismatch rejected.
        SceneFrame unknownFrame = buildFrame();
        SceneNode unknownNode = unknownFrame.nodes.get(1);
        unknownNode.typedProperties.put(999, new SceneTypedProperty(999,
                SceneSemantics.PROPERTY_TYPE_U32, new byte[] {7, 0, 0, 0}));
        SceneFrame parsedUnknown = SceneCodec.decodeFrame(
                SceneWriter.serializeFrame(unknownFrame));
        check(parsedUnknown != null, "unknown property accepted");
        check(!parsedUnknown.nodes.get(1).typedProperties.containsKey(999),
                "unknown property skipped");

        SceneFrame badType = buildFrame();
        badType.nodes.get(1).typedProperties.put(
                SceneSemantics.PROPERTY_KEY_PLATFORM_WIDGET,
                new SceneTypedProperty(SceneSemantics.PROPERTY_KEY_PLATFORM_WIDGET,
                        SceneSemantics.PROPERTY_TYPE_I32, new byte[] {1, 0, 0, 0}));
        check(SceneCodec.decodeFrame(SceneWriter.serializeFrame(badType)) == null,
                "property type mismatch rejected");

        SceneFrame missingRef = buildFrame();
        byte[] refPayload = new byte[] {99, 0, 0, 0};
        missingRef.nodes.get(1).typedProperties.put(998, new SceneTypedProperty(998,
                SceneSemantics.PROPERTY_TYPE_RESOURCE_REF, refPayload));
        check(SceneCodec.decodeFrame(SceneWriter.serializeFrame(missingRef)) == null,
                "missing resource ref rejected");

        // Transactional Store.
        SceneStore store = new SceneStore();
        SceneCommittedEvent first = store.commitFrame(SceneCodec.decodeFrame(full));
        check(first != null && first.full && first.revision == 7, "store full commit");
        check(store.node(102) != null && store.children(101).size() == 1,
                "store indexes");
        SceneFrame badParent = buildFrame();
        badParent.revision = 8;
        badParent.nodes.get(1).parentId = 777;
        check(store.commitFrame(badParent) == null, "bad parent rejected");
        check(store.revision() == 7 && store.node(102) != null,
                "failed full keeps old scene");
        SceneCommittedEvent patchedEvent = store.commitPatch(SceneCodec.decodePatch(patchBytes));
        check(patchedEvent != null && patchedEvent.revision == 8
                && patchedEvent.damageRects.size() >= 1, "patch commit");
        check(store.node(102) != null && "scene-patch".equals(store.node(102).text),
                "patch applied");
        check(store.node(102).generation == 2,
                "node generation update applied");
        check(store.revision() == 8, "revision advanced");
        ScenePatch stale = SceneCodec.decodePatch(patchBytes);
        check(store.commitPatch(stale) == null, "stale base revision rejected");
        check(store.revision() == 8, "failed patch keeps old scene");
        ScenePatch staleCopy = SceneCodec.decodePatch(patchBytes);
        staleCopy.baseRevision = 7;
        check(store.commitPatch(staleCopy) == null,
                "stale patch base rejected even after decode");

        // Layer upsert: untouched layers survive a partial layer patch.
        SceneFrame twoLayers = buildFrame();
        SceneLayer popup = new SceneLayer();
        popup.layerId = 22;
        popup.windowId = 22;
        popup.rootId = 103;
        popup.kind = SceneSemantics.LAYER_POPUP;
        popup.zOrder = 3;
        popup.visible = true;
        twoLayers.layers.add(popup);
        SceneNode popupRoot = new SceneNode();
        popupRoot.processId = 7;
        popupRoot.windowId = 22;
        popupRoot.objectId = 103;
        popupRoot.layerId = 22;
        popupRoot.kind = SceneSemantics.NODE_GROUP;
        popupRoot.contentKind = SceneSemantics.CONTENT_GROUP;
        popupRoot.renderPath = SceneSemantics.RENDER_PATH_CANVAS;
        popupRoot.semanticRole = SceneSemantics.SCENE_ROLE_POPUP_ROOT;
        popupRoot.bounds[2] = 100;
        popupRoot.bounds[3] = 100;
        popupRoot.matrix[0] = 1;
        popupRoot.matrix[4] = 1;
        twoLayers.nodes.add(popupRoot);
        twoLayers.revision = 100;
        SceneStore layerStore = new SceneStore();
        check(layerStore.commitFrame(twoLayers) != null, "two-layer commit");
        SceneFrame layerPatchFrame = SceneCodec.decodeFrame(
                SceneWriter.serializeFrame(twoLayers));
        check(layerPatchFrame != null, "two-layer clone decode");
        layerPatchFrame.layers.get(0).dimAlpha = 0.9f;
        ScenePatch layerPatch = new ScenePatch();
        layerPatch.baseRevision = 100;
        layerPatch.revision = 101;
        layerPatch.viewportWidth = 720;
        layerPatch.viewportHeight = 1280;
        layerPatch.layers.add(layerPatchFrame.layers.get(0));
        SceneIndex layerBaseIndex = layerStore.index();
        check(layerStore.commitPatch(layerPatch) != null, "partial layer patch");
        check(layerStore.index() == layerBaseIndex,
                "layer-only patch reuses existing indexes");
        check(layerStore.layers().size() == 2, "untouched layer survives upsert");
        check(Math.abs(layerStore.index().layer(11).dimAlpha - 0.9f) < 0.001f,
                "changed layer upserted");
        check(layerStore.fullValidationCount() == 1
                        && layerStore.fullIndexRebuildCount() == 1,
                "layer-only patch avoids full validation and rebuild");

        SceneFrame orderFrame = buildFrame();
        SceneLayer orderPopup = new SceneLayer();
        orderPopup.layerId = 22;
        orderPopup.windowId = 22;
        orderPopup.rootId = 103;
        orderPopup.kind = SceneSemantics.LAYER_POPUP;
        orderPopup.zOrder = 3;
        orderPopup.visible = true;
        orderFrame.layers.add(orderPopup);
        SceneNode orderPopupRoot = new SceneNode();
        orderPopupRoot.processId = 7;
        orderPopupRoot.windowId = 22;
        orderPopupRoot.objectId = 103;
        orderPopupRoot.layerId = 22;
        orderPopupRoot.kind = SceneSemantics.NODE_GROUP;
        orderPopupRoot.contentKind = SceneSemantics.CONTENT_GROUP;
        orderPopupRoot.renderPath = SceneSemantics.RENDER_PATH_CANVAS;
        orderPopupRoot.semanticRole = SceneSemantics.SCENE_ROLE_POPUP_ROOT;
        orderPopupRoot.bounds[2] = 100;
        orderPopupRoot.bounds[3] = 100;
        orderPopupRoot.matrix[0] = 1;
        orderPopupRoot.matrix[4] = 1;
        orderFrame.nodes.add(orderPopupRoot);
        orderFrame.revision = 7;
        SceneStore layerOrderStore = new SceneStore();
        check(layerOrderStore.commitFrame(orderFrame) != null,
                "layer-order base commit");
        SceneIndex layerOrderIndex = layerOrderStore.index();
        check(layerOrderStore.index().treeOrder(101)
                        < layerOrderStore.index().treeOrder(103),
                "layer-order initial tree traversal");
        SceneLayer movedLayer = buildFrame().layers.get(0);
        movedLayer.zOrder = 4;
        ScenePatch layerOrderPatch = new ScenePatch();
        layerOrderPatch.baseRevision = 7;
        layerOrderPatch.revision = 8;
        layerOrderPatch.viewportWidth = 720;
        layerOrderPatch.viewportHeight = 1280;
        layerOrderPatch.layers.add(movedLayer);
        check(layerOrderStore.commitPatch(layerOrderPatch) != null
                        && layerOrderStore.index() == layerOrderIndex
                        && layerOrderStore.layers().get(0).layerId == 22
                        && layerOrderStore.layers().get(1).layerId == 11
                        && layerOrderStore.index().treeOrder(103)
                        < layerOrderStore.index().treeOrder(101),
                "layer z-order update reuses indexes and refreshes lazy tree order");
        check(layerOrderStore.fullValidationCount() == 1
                        && layerOrderStore.fullIndexRebuildCount() == 1,
                "layer z-order patch avoids full validation and rebuild");

        SceneStore badFocusStore = new SceneStore();
        check(badFocusStore.commitFrame(buildFrame()) != null,
                "bad-focus base commit");
        SceneIndex badFocusIndex = badFocusStore.index();
        SceneLayer badFocusLayer = buildFrame().layers.get(0);
        badFocusLayer.focusScope = 999;
        ScenePatch badFocusPatch = new ScenePatch();
        badFocusPatch.baseRevision = 7;
        badFocusPatch.revision = 8;
        badFocusPatch.viewportWidth = 720;
        badFocusPatch.viewportHeight = 1280;
        badFocusPatch.layers.add(badFocusLayer);
        check(badFocusStore.commitPatch(badFocusPatch) == null
                        && badFocusStore.index() == badFocusIndex
                        && badFocusStore.revision() == 7,
                "layer focus-scope validation rejects without changing store");

        SceneStore resourceStore = new SceneStore();
        check(resourceStore.commitFrame(SceneCodec.decodeFrame(full)) != null,
                "resource-only base commit");
        SceneIndex resourceIndex = resourceStore.index();
        SceneResource changedResource = buildFrame().resources.get(201);
        changedResource.generation = 4;
        changedResource.bytes = new byte[] {9, 8};
        ScenePatch resourcePatch = new ScenePatch();
        resourcePatch.baseRevision = 7;
        resourcePatch.revision = 8;
        resourcePatch.viewportWidth = 720;
        resourcePatch.viewportHeight = 1280;
        resourcePatch.resources.add(changedResource);
        SceneCommittedEvent resourceEvent = resourceStore.commitPatch(resourcePatch);
        check(resourceEvent != null && !resourceEvent.full
                        && resourceStore.index() == resourceIndex
                        && resourceStore.index().resource(201).bytes.length == 2,
                "resource-only update reuses existing indexes");
        check(resourceEvent.previous.resources.get(201).bytes.length == 4,
                "resource-only update keeps previous frame resources");

        SceneResource addedResource = buildFrame().resources.get(201);
        addedResource.resourceId = 202;
        addedResource.generation = 1;
        addedResource.bytes = new byte[] {7};
        ScenePatch resourceAddPatch = new ScenePatch();
        resourceAddPatch.baseRevision = 8;
        resourceAddPatch.revision = 9;
        resourceAddPatch.viewportWidth = 720;
        resourceAddPatch.viewportHeight = 1280;
        resourceAddPatch.resources.add(addedResource);
        check(resourceStore.commitPatch(resourceAddPatch) != null
                        && resourceStore.index() == resourceIndex
                        && resourceStore.index().resource(202) != null,
                "resource-only upsert adds resource without full index rebuild");

        ScenePatch resourceReleasePatch = new ScenePatch();
        resourceReleasePatch.baseRevision = 9;
        resourceReleasePatch.revision = 10;
        resourceReleasePatch.viewportWidth = 720;
        resourceReleasePatch.viewportHeight = 1280;
        resourceReleasePatch.releasedResourceIds.add(202);
        check(resourceStore.commitPatch(resourceReleasePatch) != null
                        && resourceStore.index() == resourceIndex
                        && resourceStore.index().resource(202) == null,
                "resource-only release of unreferenced resource reuses index");

        ScenePatch blockedResourceRelease = new ScenePatch();
        blockedResourceRelease.baseRevision = 10;
        blockedResourceRelease.revision = 11;
        blockedResourceRelease.viewportWidth = 720;
        blockedResourceRelease.viewportHeight = 1280;
        blockedResourceRelease.releasedResourceIds.add(201);
        check(resourceStore.commitPatch(blockedResourceRelease) == null
                        && resourceStore.index() == resourceIndex
                        && resourceStore.revision() == 10
                        && resourceStore.index().resource(201) != null,
                "referenced resource release rejected without changing store");

        SceneResource replacementResource = buildFrame().resources.get(201);
        replacementResource.generation = 5;
        replacementResource.bytes = new byte[] {4, 5, 6};
        ScenePatch replaceResourcePatch = new ScenePatch();
        replaceResourcePatch.baseRevision = 10;
        replaceResourcePatch.revision = 11;
        replaceResourcePatch.viewportWidth = 720;
        replaceResourcePatch.viewportHeight = 1280;
        replaceResourcePatch.releasedResourceIds.add(201);
        replaceResourcePatch.resources.add(replacementResource);
        check(resourceStore.commitPatch(replaceResourcePatch) != null
                        && resourceStore.index() == resourceIndex
                        && resourceStore.index().resource(201).bytes.length == 3,
                "release plus re-add resource accepted incrementally");
        check(resourceStore.fullValidationCount() == 1
                        && resourceStore.fullIndexRebuildCount() == 1,
                "resource patch paths avoid full validation and rebuild");

        SceneStore detachStore = new SceneStore();
        check(detachStore.commitFrame(SceneCodec.decodeFrame(full)) != null,
                "resource-reference detach base commit");
        SceneIndex detachIndex = detachStore.index();
        ScenePatch detachNodePatch = new ScenePatch();
        detachNodePatch.baseRevision = 7;
        detachNodePatch.revision = 8;
        detachNodePatch.viewportWidth = 720;
        detachNodePatch.viewportHeight = 1280;
        detachNodePatch.removedObjectIds.add(102);
        check(detachStore.commitPatch(detachNodePatch) != null
                        && detachStore.index() == detachIndex,
                "resource-reference node removal commits");
        ScenePatch detachResourcePatch = new ScenePatch();
        detachResourcePatch.baseRevision = 8;
        detachResourcePatch.revision = 9;
        detachResourcePatch.viewportWidth = 720;
        detachResourcePatch.viewportHeight = 1280;
        detachResourcePatch.releasedResourceIds.add(201);
        check(detachStore.commitPatch(detachResourcePatch) != null
                        && detachStore.index().resource(201) == null,
                "node removal drops its reverse resource reference");
        check(detachStore.fullValidationCount() == 1
                        && detachStore.fullIndexRebuildCount() == 1,
                "node removal plus resource release avoids full validation");

        // Property-only patch fast path: only the changed node is validated
        // and the existing indexes are updated in place.
        SceneStore fastStore = new SceneStore();
        check(fastStore.commitFrame(SceneCodec.decodeFrame(full)) != null,
                "fast store base commit");
        ScenePatch fastPatch = new ScenePatch();
        fastPatch.baseRevision = 7;
        fastPatch.revision = 8;
        fastPatch.viewportWidth = 720;
        fastPatch.viewportHeight = 1280;
        SceneNode fastNode = buildFrame().nodes.get(1);
        fastNode.text = "fast-patch";
        fastPatch.nodes.add(fastNode);
        ScenePatch fastDecoded =
                SceneCodec.decodePatch(SceneWriter.serializePatch(fastPatch));
        check(fastDecoded != null, "decode fast patch");
        SceneCommittedEvent fastEvent = fastStore.commitPatch(fastDecoded);
        check(fastEvent != null && !fastEvent.full && fastEvent.revision == 8,
                "fast patch commit");
        check(fastEvent.renderOrderStable,
                "property-only patch keeps render order stable");
        check(fastEvent.identityStable,
                "property-only patch keeps accessibility ids stable");
        check(fastStore.fullValidationCount() == 1
                        && fastStore.fullIndexRebuildCount() == 1,
                "property-only patch skips full validation and index rebuild");
        check("fast-patch".equals(fastStore.node(102).text),
                "fast patch updates node");
        check(fastStore.children(101).size() == 1
                        && "fast-patch".equals(fastStore.children(101).get(0).text),
                "fast patch updates parent child index");
        check(fastStore.nodeByGuestViewId(77) == fastStore.node(102),
                "fast patch updates guest view id index");
        boolean roleUpdated = false;
        for (SceneNode node
                : fastStore.index().nodesWithRole(SceneSemantics.SCENE_ROLE_TEXT_DISPLAY)) {
            if ("fast-patch".equals(node.text)) roleUpdated = true;
        }
        check(roleUpdated, "fast patch updates role index");
        boolean pathUpdated = false;
        for (SceneNode node
                : fastStore.index().nodesWithRenderPath(SceneSemantics.RENDER_PATH_CANVAS)) {
            if ("fast-patch".equals(node.text)) pathUpdated = true;
        }
        check(pathUpdated, "fast patch updates render-path index");
        check("hello scene".equals(fastEvent.previous.nodes.get(1).text),
                "fast patch keeps previous frame immutable");

        // Node-add structural fast path: additions attached to the already
        // layer-rooted tree reuse the existing indexes and compute tree order
        // lazily; property updates to unchanged nodes may accompany them.
        SceneStore addStore = new SceneStore();
        check(addStore.commitFrame(SceneCodec.decodeFrame(full)) != null,
                "add store base commit");
        SceneIndex addBaseIndex = addStore.index();
        SceneNode addedNode = buildFrame().nodes.get(1);
        addedNode.objectId = 104;
        addedNode.guestViewId = 78;
        addedNode.generation = 1;
        addedNode.parentId = 101;
        addedNode.childIndex = 1;
        addedNode.text = "added-node";
        ScenePatch addPatch = new ScenePatch();
        addPatch.baseRevision = 7;
        addPatch.revision = 8;
        addPatch.viewportWidth = 720;
        addPatch.viewportHeight = 1280;
        addPatch.nodes.add(addedNode);
        SceneCommittedEvent addEvent = addStore.commitPatch(addPatch);
        check(addEvent != null && !addEvent.full
                        && !addEvent.renderOrderStable && !addEvent.identityStable,
                "node-add patch commits with structural flags");
        check(addStore.index() == addBaseIndex,
                "node-add patch reuses existing index");
        check(addStore.node(104) == addedNode,
                "node-add updates node index");
        check(addStore.children(101).size() == 2
                        && addStore.children(101).get(0).objectId == 102
                        && addStore.children(101).get(1).objectId == 104,
                "node-add appends child in child-index order");
        check(addStore.index().treeOrder(104)
                        > addStore.index().treeOrder(102),
                "lazy tree order includes added node");
        check(addEvent.previous.nodes.size() == 2
                        && addStore.frame().nodes.size() == 3,
                "node-add keeps previous frame immutable");

        SceneNode nestedNode = buildFrame().nodes.get(1);
        nestedNode.objectId = 105;
        nestedNode.guestViewId = 79;
        nestedNode.generation = 1;
        nestedNode.parentId = 104;
        nestedNode.childIndex = 0;
        nestedNode.text = "nested-node";
        ScenePatch nestedPatch = new ScenePatch();
        nestedPatch.baseRevision = 8;
        nestedPatch.revision = 9;
        nestedPatch.viewportWidth = 720;
        nestedPatch.viewportHeight = 1280;
        nestedPatch.nodes.add(nestedNode);
        SceneCommittedEvent nestedEvent = addStore.commitPatch(nestedPatch);
        check(nestedEvent != null
                        && addStore.children(104).size() == 1
                        && addStore.children(104).get(0).objectId == 105,
                "node-add attaches child to added parent");
        check(addStore.index().treeOrder(105)
                        > addStore.index().treeOrder(104),
                "lazy tree order covers nested additions");

        ScenePatch missingParentAdd = new ScenePatch();
        missingParentAdd.baseRevision = 9;
        missingParentAdd.revision = 10;
        missingParentAdd.viewportWidth = 720;
        missingParentAdd.viewportHeight = 1280;
        SceneNode orphanNode = buildFrame().nodes.get(1);
        orphanNode.objectId = 106;
        orphanNode.guestViewId = 80;
        orphanNode.parentId = 999;
        orphanNode.childIndex = 0;
        missingParentAdd.nodes.add(orphanNode);
        check(addStore.commitPatch(missingParentAdd) == null,
                "node-add with missing parent rejected");
        check(addStore.revision() == 9 && addStore.node(106) == null
                        && addStore.node(105) != null,
                "rejected node-add keeps previous scene");

        SceneIndex beforeInsertIndex = addStore.index();
        SceneNode middleNode = buildFrame().nodes.get(1);
        middleNode.objectId = 107;
        middleNode.guestViewId = 81;
        middleNode.parentId = 101;
        middleNode.childIndex = 0;
        ScenePatch middlePatch = new ScenePatch();
        middlePatch.baseRevision = 9;
        middlePatch.revision = 10;
        middlePatch.viewportWidth = 720;
        middlePatch.viewportHeight = 1280;
        middlePatch.nodes.add(middleNode);
        SceneCommittedEvent middleEvent = addStore.commitPatch(middlePatch);
        check(middleEvent != null && addStore.node(107) != null,
                "non-appended child is inserted incrementally");
        check(addStore.index() == beforeInsertIndex,
                "non-appended child reuses existing indexes");
        SceneIndex afterFallbackIndex = addStore.index();
        SceneNode afterFallbackNode = buildFrame().nodes.get(1);
        afterFallbackNode.objectId = 108;
        afterFallbackNode.guestViewId = 82;
        afterFallbackNode.parentId = 101;
        afterFallbackNode.childIndex = 2;
        ScenePatch afterFallbackPatch = new ScenePatch();
        afterFallbackPatch.baseRevision = 10;
        afterFallbackPatch.revision = 11;
        afterFallbackPatch.viewportWidth = 720;
        afterFallbackPatch.viewportHeight = 1280;
        afterFallbackPatch.nodes.add(afterFallbackNode);
        check(addStore.commitPatch(afterFallbackPatch) != null
                        && addStore.node(108) != null
                        && addStore.index() == afterFallbackIndex,
                "node-add fast path continues after insertion");
        check(addStore.fullValidationCount() == 1
                        && addStore.fullIndexRebuildCount() == 1,
                "node structural patches avoid full validation and rebuild");

        // Node-remove structural fast path.
        SceneStore removeStore = new SceneStore();
        check(removeStore.commitFrame(SceneCodec.decodeFrame(full)) != null,
                "remove store base commit");
        SceneIndex removeBaseIndex = removeStore.index();
        ScenePatch removePatch = new ScenePatch();
        removePatch.baseRevision = 7;
        removePatch.revision = 8;
        removePatch.viewportWidth = 720;
        removePatch.viewportHeight = 1280;
        removePatch.removedObjectIds.add(102);
        SceneCommittedEvent removeEvent = removeStore.commitPatch(removePatch);
        check(removeEvent != null && !removeEvent.full
                        && !removeEvent.renderOrderStable
                        && !removeEvent.identityStable,
                "node-remove patch commits with structural flags");
        check(removeStore.index() == removeBaseIndex,
                "node-remove patch reuses existing index");
        check(removeStore.node(102) == null && removeStore.node(101) != null
                        && removeStore.children(101).isEmpty(),
                "node-remove updates node and child indexes");
        check(removeEvent.previous.nodes.size() == 2
                        && removeStore.frame().nodes.size() == 1,
                "node-remove keeps previous frame immutable");

        SceneNode afterRemoval = buildFrame().nodes.get(1);
        afterRemoval.objectId = 104;
        afterRemoval.guestViewId = 78;
        afterRemoval.parentId = 101;
        afterRemoval.childIndex = 0;
        ScenePatch afterRemovalPatch = new ScenePatch();
        afterRemovalPatch.baseRevision = 8;
        afterRemovalPatch.revision = 9;
        afterRemovalPatch.viewportWidth = 720;
        afterRemovalPatch.viewportHeight = 1280;
        afterRemovalPatch.nodes.add(afterRemoval);
        check(removeStore.commitPatch(afterRemovalPatch) != null
                        && removeStore.index() == removeBaseIndex
                        && removeStore.node(104) != null,
                "node-add fast path works after node removal");
        check(removeStore.fullValidationCount() == 1
                        && removeStore.fullIndexRebuildCount() == 1,
                "node removal avoids full validation and rebuild");

        SceneStore rootRemoveStore = new SceneStore();
        check(rootRemoveStore.commitFrame(buildFrame()) != null,
                "root-remove base commit");
        ScenePatch rootRemovePatch = new ScenePatch();
        rootRemovePatch.baseRevision = 7;
        rootRemovePatch.revision = 8;
        rootRemovePatch.viewportWidth = 720;
        rootRemovePatch.viewportHeight = 1280;
        rootRemovePatch.removedObjectIds.add(101);
        check(rootRemoveStore.commitPatch(rootRemovePatch) == null
                        && rootRemoveStore.node(101) != null
                        && rootRemoveStore.revision() == 7,
                "removing a layer root rejected without changing store");
        check(rootRemoveStore.fullValidationCount() == 2
                        && rootRemoveStore.fullIndexRebuildCount() == 1,
                "unsupported layer-root removal falls back to full validation");

        SceneFrame refFrame = buildFrame();
        refFrame.nodes.get(0).typedProperties.put(777,
                new SceneTypedProperty(777, SceneSemantics.PROPERTY_TYPE_NODE_REF,
                        new byte[] {(byte) 102, 0, 0, 0}));
        SceneStore refStore = new SceneStore();
        check(refStore.commitFrame(refFrame) != null, "node-ref base commit");
        SceneIndex refIndex = refStore.index();
        ScenePatch blockedRemove = new ScenePatch();
        blockedRemove.baseRevision = 7;
        blockedRemove.revision = 8;
        blockedRemove.viewportWidth = 720;
        blockedRemove.viewportHeight = 1280;
        blockedRemove.removedObjectIds.add(102);
        check(refStore.commitPatch(blockedRemove) == null
                        && refStore.node(102) != null
                        && refStore.index() == refIndex
                        && refStore.revision() == 7,
                "incremental removal with live NodeRef rejected");

        ScenePatch refPatch = new ScenePatch();
        refPatch.baseRevision = 7;
        refPatch.revision = 8;
        refPatch.viewportWidth = 720;
        refPatch.viewportHeight = 1280;
        refPatch.removedObjectIds.add(102);
        SceneNode rootWithoutRef = buildFrame().nodes.get(0);
        refPatch.nodes.add(rootWithoutRef);
        SceneCommittedEvent refEvent = refStore.commitPatch(refPatch);
        check(refEvent != null && refStore.index() == refIndex
                        && refStore.node(102) == null,
                "removal with NodeRef source update reuses index");
        check(!refStore.node(101).typedProperties.containsKey(777),
                "removal applies the NodeRef source update");

        SceneFrame stillRefFrame = buildFrame();
        stillRefFrame.nodes.get(0).typedProperties.put(777,
                new SceneTypedProperty(777, SceneSemantics.PROPERTY_TYPE_NODE_REF,
                        new byte[] {(byte) 102, 0, 0, 0}));
        SceneStore stillRefStore = new SceneStore();
        check(stillRefStore.commitFrame(stillRefFrame) != null,
                "still-ref base commit");
        ScenePatch stillRefPatch = new ScenePatch();
        stillRefPatch.baseRevision = 7;
        stillRefPatch.revision = 8;
        stillRefPatch.viewportWidth = 720;
        stillRefPatch.viewportHeight = 1280;
        stillRefPatch.removedObjectIds.add(102);
        SceneNode rootStillRef = buildFrame().nodes.get(0);
        rootStillRef.typedProperties.put(777,
                new SceneTypedProperty(777, SceneSemantics.PROPERTY_TYPE_NODE_REF,
                        new byte[] {(byte) 102, 0, 0, 0}));
        stillRefPatch.nodes.add(rootStillRef);
        check(stillRefStore.commitPatch(stillRefPatch) == null
                        && stillRefStore.node(102) != null,
                "updated NodeRef source still pointing at removed node rejected");

        SceneFrame structureFrame = buildFrame();
        SceneNode extraChild = buildFrame().nodes.get(1);
        extraChild.objectId = 104;
        extraChild.guestViewId = 78;
        extraChild.parentId = 101;
        extraChild.childIndex = 1;
        extraChild.text = "extra-child";
        structureFrame.nodes.add(extraChild);
        SceneStore structureStore = new SceneStore();
        check(structureStore.commitFrame(structureFrame) != null,
                "structural-update base commit");
        SceneIndex structureIndex = structureStore.index();
        SceneNode moved = buildFrame().nodes.get(1);
        moved.parentId = 104;
        moved.childIndex = 0;
        moved.generation = 2;
        SceneNode movedParent = buildFrame().nodes.get(1);
        movedParent.objectId = 104;
        movedParent.guestViewId = 78;
        movedParent.parentId = 101;
        movedParent.childIndex = 0;
        movedParent.text = "extra-child";
        ScenePatch structurePatch = new ScenePatch();
        structurePatch.baseRevision = 7;
        structurePatch.revision = 8;
        structurePatch.viewportWidth = 720;
        structurePatch.viewportHeight = 1280;
        structurePatch.nodes.add(moved);
        structurePatch.nodes.add(movedParent);
        SceneCommittedEvent structureEvent =
                structureStore.commitPatch(structurePatch);
        check(structureEvent != null && !structureEvent.full
                        && !structureEvent.renderOrderStable
                        && !structureEvent.identityStable,
                "structural update commits with structural flags");
        check(structureStore.index() == structureIndex,
                "structural update reuses existing index");
        check(structureStore.node(102).parentId == 104
                        && structureStore.children(101).size() == 1
                        && structureStore.children(101).get(0).objectId == 104
                        && structureStore.children(104).size() == 1
                        && structureStore.children(104).get(0).objectId == 102,
                "structural update moves parent/child membership");
        check(structureStore.index().treeOrder(104)
                        < structureStore.index().treeOrder(102),
                "lazy tree order follows reparenting");

        SceneNode reclassed = buildFrame().nodes.get(1);
        reclassed.parentId = 104;
        reclassed.childIndex = 0;
        reclassed.generation = 2;
        reclassed.semanticRole = SceneSemantics.SCENE_ROLE_ACTION_CLICK;
        reclassed.renderPath = SceneSemantics.RENDER_PATH_HOST_VIEW;
        reclassed.guestViewId = 99;
        ScenePatch reclassPatch = new ScenePatch();
        reclassPatch.baseRevision = 8;
        reclassPatch.revision = 9;
        reclassPatch.viewportWidth = 720;
        reclassPatch.viewportHeight = 1280;
        reclassPatch.nodes.add(reclassed);
        SceneCommittedEvent reclassEvent = structureStore.commitPatch(reclassPatch);
        check(reclassEvent != null && structureStore.index() == structureIndex
                        && structureStore.node(102).semanticRole
                        == SceneSemantics.SCENE_ROLE_ACTION_CLICK
                        && structureStore.nodeByGuestViewId(99)
                        == structureStore.node(102),
                "structural update refreshes role/path/guest-view indexes");
        check(structureStore.fullValidationCount() == 1
                        && structureStore.fullIndexRebuildCount() == 1,
                "structural updates avoid full validation and rebuild");

        SceneStore cycleStore = new SceneStore();
        check(cycleStore.commitFrame(buildFrame()) != null,
                "cycle-check base commit");
        SceneIndex cycleIndex = cycleStore.index();
        SceneNode cycleRoot = buildFrame().nodes.get(0);
        cycleRoot.parentId = 102;
        cycleRoot.childIndex = 0;
        ScenePatch cyclePatch = new ScenePatch();
        cyclePatch.baseRevision = 7;
        cyclePatch.revision = 8;
        cyclePatch.viewportWidth = 720;
        cyclePatch.viewportHeight = 1280;
        cyclePatch.nodes.add(cycleRoot);
        check(cycleStore.commitPatch(cyclePatch) == null
                        && cycleStore.index() == cycleIndex
                        && cycleStore.revision() == 7
                        && cycleStore.node(101).parentId == -1,
                "structural update cycle rejected without changing store");

        SceneStore addWithShiftStore = new SceneStore();
        check(addWithShiftStore.commitFrame(buildFrame()) != null,
                "add-with-shift base commit");
        SceneIndex addWithShiftIndex = addWithShiftStore.index();
        SceneNode shiftedExisting = buildFrame().nodes.get(1);
        shiftedExisting.childIndex = 1;
        SceneNode addedFirst = buildFrame().nodes.get(1);
        addedFirst.objectId = 104;
        addedFirst.guestViewId = 78;
        addedFirst.parentId = 101;
        addedFirst.childIndex = 0;
        addedFirst.text = "added-first";
        ScenePatch addWithShiftPatch = new ScenePatch();
        addWithShiftPatch.baseRevision = 7;
        addWithShiftPatch.revision = 8;
        addWithShiftPatch.viewportWidth = 720;
        addWithShiftPatch.viewportHeight = 1280;
        addWithShiftPatch.nodes.add(shiftedExisting);
        addWithShiftPatch.nodes.add(addedFirst);
        check(addWithShiftStore.commitPatch(addWithShiftPatch) != null
                        && addWithShiftStore.index() == addWithShiftIndex
                        && addWithShiftStore.children(101).size() == 2
                        && addWithShiftStore.children(101).get(0).objectId == 104
                        && addWithShiftStore.children(101).get(1).objectId == 102
                        && addWithShiftStore.index().treeOrder(104)
                        < addWithShiftStore.index().treeOrder(102),
                "combined add plus child-index shift reuses index");

        SceneFrame removeShiftFrame = buildFrame();
        SceneNode secondChild = buildFrame().nodes.get(1);
        secondChild.objectId = 104;
        secondChild.guestViewId = 78;
        secondChild.parentId = 101;
        secondChild.childIndex = 1;
        secondChild.text = "second-child";
        removeShiftFrame.nodes.add(secondChild);
        SceneStore removeWithShiftStore = new SceneStore();
        check(removeWithShiftStore.commitFrame(removeShiftFrame) != null,
                "remove-with-shift base commit");
        SceneIndex removeWithShiftIndex = removeWithShiftStore.index();
        SceneNode remainingChild = buildFrame().nodes.get(1);
        remainingChild.objectId = 104;
        remainingChild.guestViewId = 78;
        remainingChild.parentId = 101;
        remainingChild.childIndex = 0;
        remainingChild.text = "second-child";
        ScenePatch removeWithShiftPatch = new ScenePatch();
        removeWithShiftPatch.baseRevision = 7;
        removeWithShiftPatch.revision = 8;
        removeWithShiftPatch.viewportWidth = 720;
        removeWithShiftPatch.viewportHeight = 1280;
        removeWithShiftPatch.removedObjectIds.add(102);
        removeWithShiftPatch.nodes.add(remainingChild);
        check(removeWithShiftStore.commitPatch(removeWithShiftPatch) != null
                        && removeWithShiftStore.index() == removeWithShiftIndex
                        && removeWithShiftStore.node(102) == null
                        && removeWithShiftStore.children(101).size() == 1
                        && removeWithShiftStore.children(101).get(0).objectId == 104,
                "combined remove plus child-index shift reuses index");

        SceneStore mixedStore = new SceneStore();
        check(mixedStore.commitFrame(removeShiftFrame) != null,
                "mixed add/remove base commit");
        SceneIndex mixedIndex = mixedStore.index();
        SceneNode replacementChild = buildFrame().nodes.get(1);
        replacementChild.objectId = 105;
        replacementChild.guestViewId = 79;
        replacementChild.parentId = 101;
        replacementChild.childIndex = 0;
        replacementChild.text = "replacement-child";
        ScenePatch mixedPatch = new ScenePatch();
        mixedPatch.baseRevision = 7;
        mixedPatch.revision = 8;
        mixedPatch.viewportWidth = 720;
        mixedPatch.viewportHeight = 1280;
        mixedPatch.removedObjectIds.add(102);
        mixedPatch.nodes.add(replacementChild);
        check(mixedStore.commitPatch(mixedPatch) != null
                        && mixedStore.index() == mixedIndex
                        && mixedStore.node(102) == null
                        && mixedStore.node(105) != null
                        && mixedStore.children(101).size() == 2
                        && mixedStore.children(101).get(0).objectId == 105
                        && mixedStore.children(101).get(1).objectId == 104,
                "mixed add/remove node patch reuses index");
        check(addWithShiftStore.fullValidationCount() == 1
                        && removeWithShiftStore.fullValidationCount() == 1
                        && mixedStore.fullValidationCount() == 1
                        && mixedStore.fullIndexRebuildCount() == 1,
                "combined node patch shapes avoid full validation and rebuild");

        ScenePatch invalidFast = new ScenePatch();
        invalidFast.baseRevision = 8;
        invalidFast.revision = 9;
        invalidFast.viewportWidth = 720;
        invalidFast.viewportHeight = 1280;
        SceneNode invalidNode = buildFrame().nodes.get(1);
        invalidNode.drawResourceId = 999;
        invalidNode.text = "must-fail";
        invalidFast.nodes.add(invalidNode);
        ScenePatch invalidDecoded =
                SceneCodec.decodePatch(SceneWriter.serializePatch(invalidFast));
        check(invalidDecoded != null, "invalid fast patch decodes");
        check(fastStore.commitPatch(invalidDecoded) == null,
                "invalid fast patch rejected");
        check("fast-patch".equals(fastStore.node(102).text)
                        && fastStore.revision() == 8,
                "rejected fast patch keeps previous scene");

        ScenePatch invalidStructure = new ScenePatch();
        invalidStructure.baseRevision = 8;
        invalidStructure.revision = 9;
        invalidStructure.viewportWidth = 720;
        invalidStructure.viewportHeight = 1280;
        SceneNode movedNode = buildFrame().nodes.get(1);
        movedNode.parentId = 777;
        invalidStructure.nodes.add(movedNode);
        ScenePatch invalidStructureDecoded =
                SceneCodec.decodePatch(SceneWriter.serializePatch(invalidStructure));
        check(invalidStructureDecoded != null, "invalid structural patch decodes");
        check(fastStore.commitPatch(invalidStructureDecoded) == null,
                "invalid structural patch falls back to full validation");
        check("fast-patch".equals(fastStore.node(102).text)
                        && fastStore.revision() == 8,
                "invalid structural patch keeps previous scene");

        SceneStore orderStore = new SceneStore();
        check(orderStore.commitFrame(SceneCodec.decodeFrame(full)) != null,
                "render-order store base commit");
        ScenePatch orderPatch = new ScenePatch();
        orderPatch.baseRevision = 7;
        orderPatch.revision = 8;
        orderPatch.viewportWidth = 720;
        orderPatch.viewportHeight = 1280;
        SceneNode elevated = buildFrame().nodes.get(0);
        elevated.elevation = 4f;
        orderPatch.nodes.add(elevated);
        ScenePatch orderDecoded =
                SceneCodec.decodePatch(SceneWriter.serializePatch(orderPatch));
        check(orderDecoded != null, "elevation patch decodes");
        SceneCommittedEvent orderEvent = orderStore.commitPatch(orderDecoded);
        check(orderEvent != null && !orderEvent.renderOrderStable,
                "elevation change invalidates cached render order");

        ScenePatch generationPatch = new ScenePatch();
        generationPatch.baseRevision = 8;
        generationPatch.revision = 9;
        generationPatch.viewportWidth = 720;
        generationPatch.viewportHeight = 1280;
        SceneNode regenerated = buildFrame().nodes.get(1);
        regenerated.generation = 2;
        generationPatch.nodes.add(regenerated);
        ScenePatch generationDecoded =
                SceneCodec.decodePatch(SceneWriter.serializePatch(generationPatch));
        check(generationDecoded != null, "generation patch decodes");
        SceneCommittedEvent generationEvent =
                orderStore.commitPatch(generationDecoded);
        check(generationEvent != null && !generationEvent.identityStable
                        && generationEvent.renderOrderStable,
                "generation change refreshes accessibility but keeps render order");
        store.clear();
        check(store.frame() == null && store.nodes().isEmpty(), "store clear");
        System.out.println("SCENE RUNTIME SELF TEST PASS");
    }
}
