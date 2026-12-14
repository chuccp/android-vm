import com.dexvm.host.scene.codec.SceneCodec;
import com.dexvm.host.scene.codec.SceneWriter;
import com.dexvm.host.scene.model.SceneCommittedEvent;
import com.dexvm.host.scene.model.SceneFrame;
import com.dexvm.host.scene.model.SceneLayer;
import com.dexvm.host.scene.model.SceneNode;
import com.dexvm.host.scene.model.ScenePatch;
import com.dexvm.host.scene.model.SceneResource;
import com.dexvm.host.scene.model.SceneSemantics;
import com.dexvm.host.scene.model.SceneStore;
import com.dexvm.host.scene.model.SceneTypedProperty;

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
        frame.revision = 7;
        frame.viewportWidth = 720;
        frame.viewportHeight = 1280;

        SceneLayer layer = new SceneLayer();
        layer.layerId = 11;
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
        resource.resourceId = 201;
        resource.generation = 3;
        resource.kind = 1;
        resource.bytes = new byte[] {1, 2, 3, 4};
        frame.resources.put(resource.resourceId, resource);

        SceneNode root = new SceneNode();
        root.objectId = 101;
        root.generation = 1;
        root.layerId = 11;
        root.kind = SceneSemantics.NODE_GROUP;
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
        label.objectId = 102;
        label.guestViewId = 77;
        label.generation = 1;
        label.layerId = 11;
        label.parentId = 101;
        label.childIndex = 0;
        label.kind = SceneSemantics.NODE_TEXT;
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
                "scene version 10");
        check((full[6] & 0xFF) == 1, "full frame kind");

        SceneFrame parsed = SceneCodec.decodeFrame(full);
        check(parsed != null, "decode full frame: " + SceneCodec.lastError());
        check(parsed.revision == 7, "revision");
        check(parsed.layers.size() == 1, "layer count");
        SceneLayer layer = parsed.layers.get(0);
        check(layer.modal, "layer modal");
        check(layer.dimAlpha == 0.5f, "layer dim alpha");
        check(layer.rootCardBounds[3] == 400, "layer card bounds");
        check(layer.transitionProgress == 0.75f, "layer transition");
        check(parsed.nodes.size() == 2, "node count");
        SceneNode root = parsed.nodes.get(0);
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
        check(parsed.resources.get(201).bytes.length == 4, "resource bytes");

        // Patch round-trip.
        ScenePatch patch = new ScenePatch();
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
        popup.rootId = 103;
        popup.kind = SceneSemantics.LAYER_POPUP;
        popup.zOrder = 3;
        popup.visible = true;
        twoLayers.layers.add(popup);
        SceneNode popupRoot = new SceneNode();
        popupRoot.objectId = 103;
        popupRoot.layerId = 22;
        popupRoot.kind = SceneSemantics.NODE_GROUP;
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
        check(layerStore.commitPatch(layerPatch) != null, "partial layer patch");
        check(layerStore.layers().size() == 2, "untouched layer survives upsert");
        check(Math.abs(layerStore.index().layer(11).dimAlpha - 0.9f) < 0.001f,
                "changed layer upserted");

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
