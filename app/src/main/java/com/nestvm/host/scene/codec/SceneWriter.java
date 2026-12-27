package com.nestvm.host.scene.codec;

import com.nestvm.host.scene.model.SceneFrame;
import com.nestvm.host.scene.model.SceneLayer;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.ScenePatch;
import com.nestvm.host.scene.model.SceneResource;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneTypedProperty;

import java.io.ByteArrayOutputStream;
import java.nio.charset.StandardCharsets;

/**
 * Symmetric SCN1 v12 writer. The host normally only decodes; this exists for
 * protocol tests and diagnostics round-trips.
 */
public final class SceneWriter {
    private static final class Sink {
        final ByteArrayOutputStream out = new ByteArrayOutputStream();

        void u8(int value) { out.write(value & 0xFF); }
        void u16(int value) {
            u8(value); u8(value >> 8);
        }
        void u32(int value) {
            u8(value); u8(value >> 8); u8(value >> 16); u8(value >> 24);
        }
        void u64(long value) {
            for (int shift = 0; shift < 64; shift += 8) {
                u8((int) (value >>> shift));
            }
        }
        void i32(int value) { u32(value); }
        void f32(float value) { u32(Float.floatToIntBits(value)); }
        void bytes(byte[] value) {
            u32(value.length);
            out.write(value, 0, value.length);
        }
        void string(String value) {
            byte[] bytes = (value == null ? "" : value)
                    .getBytes(StandardCharsets.UTF_8);
            u32(bytes.length);
            out.write(bytes, 0, bytes.length);
        }
        void array(int[] values) {
            for (int value : values) i32(value);
        }
        void floats(float[] values) {
            for (float value : values) f32(value);
        }
    }

    public static byte[] serializeFrame(SceneFrame frame) {
        Sink payload = new Sink();
        payload.u32(frame.processId);
        payload.u64(frame.snapshotId);
        payload.u64(frame.frameToken);
        payload.i32(frame.viewportWidth);
        payload.i32(frame.viewportHeight);
        payload.u32(frame.layers.size());
        for (SceneLayer layer : frame.layers) writeLayer(payload, layer);
        payload.u32(frame.nodes.size());
        for (SceneNode node : frame.nodes) writeNode(payload, node);
        payload.u32(frame.resources.size());
        for (SceneResource resource : frame.resources.values()) {
            writeResource(payload, resource);
        }
        return envelope(SceneCodec.KIND_FULL, frame.revision, payload.out.toByteArray());
    }

    public static byte[] serializePatch(ScenePatch patch) {
        Sink payload = new Sink();
        payload.u32(patch.processId);
        payload.u32(patch.baseRevision);
        payload.u64(patch.snapshotId);
        payload.u64(patch.frameToken);
        payload.i32(patch.viewportWidth);
        payload.i32(patch.viewportHeight);
        payload.array(patch.damage);
        payload.u32(patch.damageRects.size());
        for (int[] rect : patch.damageRects) payload.array(rect);
        payload.u32(patch.layers.size());
        for (SceneLayer layer : patch.layers) writeLayer(payload, layer);
        payload.u32(patch.nodes.size());
        for (SceneNode node : patch.nodes) writeNode(payload, node);
        payload.u32(patch.removedObjectIds.size());
        for (Integer id : patch.removedObjectIds) payload.u32(id);
        payload.u32(patch.resources.size());
        for (SceneResource resource : patch.resources) {
            writeResource(payload, resource);
        }
        payload.u32(patch.releasedResourceIds.size());
        for (Integer id : patch.releasedResourceIds) payload.u32(id);
        return envelope(SceneCodec.KIND_PATCH, patch.revision, payload.out.toByteArray());
    }

    private static byte[] envelope(int kind, int revision, byte[] payload) {
        Sink sink = new Sink();
        sink.u8('S'); sink.u8('C'); sink.u8('N'); sink.u8('1');
        sink.u16(SceneSemantics.VERSION);
        sink.u8(kind);
        sink.u32(0); // flags
        sink.u32(revision);
        sink.u32(payload.length);
        sink.out.write(payload, 0, payload.length);
        return sink.out.toByteArray();
    }

    private static void writeLayer(Sink out, SceneLayer layer) {
        out.u32(layer.layerId);
        out.u32(layer.windowId);
        out.u32(layer.rootId);
        out.u8(layer.kind);
        out.u8(layer.modal ? 1 : 0);
        out.u8(layer.outsideTapPolicy);
        out.u8(layer.visible ? 1 : 0);
        out.i32(layer.zOrder);
        out.u32(layer.dimColor);
        out.f32(layer.dimAlpha);
        out.u32(layer.focusScope);
        out.array(layer.rootCardBounds);
        out.f32(layer.transitionProgress);
        out.u32(layer.flags);
    }

    private static void writeNode(Sink out, SceneNode node) {
        out.u32(node.processId);
        out.u32(node.windowId);
        out.u32(node.objectId);
        out.u32(node.generation);
        out.u32(node.layerId);
        out.u32(node.parentId);
        out.u32(node.childIndex);
        out.u8(node.renderPath);
        out.u8(node.semanticRole);
        out.u8(node.kind);
        out.u8(node.contentKind);
        out.u8(node.surfaceExternalActive ? 1 : 0);
        out.u32(node.visualTraits);
        out.u32(node.hostViewId);
        out.i32(node.guestViewId);
        out.i32(node.guestSurfaceId);
        out.array(node.bounds);
        out.floats(node.matrix);
        out.array(node.clip);
        out.f32(node.zOrder);
        out.array(node.overscroll);
        out.f32(node.alpha);
        out.f32(node.elevation);
        out.u32(node.flags);
        out.u32(node.backgroundColor);
        out.u32(node.backgroundTint);
        out.u32(node.drawResourceId);
        out.u32(node.imageResourceId);
        out.u32(node.textSpanResourceId);
        out.u32(node.backgroundResourceId);
        out.i32(node.guestImageResource);
        out.i32(node.guestBackgroundResource);
        out.i32(node.guestButtonResource);
        out.array(node.compoundDrawableSide);
        out.i32(node.compoundDrawablePadding);
        out.u32(node.compoundDrawableTint);
        out.i32(node.imageScaleType);
        out.i32(node.inputType);
        out.string(node.text);
        out.f32(node.textSize);
        out.u32(node.textColor);
        out.i32(node.textGravity);
        out.i32(node.textMaxLines);
        out.i32(node.textEllipsize);
        out.i32(node.textStyle);
        out.f32(node.letterSpacing);
        out.f32(node.lineSpacingExtra);
        out.f32(node.lineSpacingMultiplier);
        out.u8(node.includeFontPadding ? 1 : 0);
        out.u8(node.navIcon ? 1 : 0);
        out.u8(node.hasMenu ? 1 : 0);
        out.array(node.padding);
        out.string(node.contentDescription);
        out.string(node.subtitle);
        out.string(node.className);
        out.u8(node.accessibilityRole);
        out.u8(node.accessibilityImportance);
        out.u8(node.accessibilityLiveRegion);
        out.u8(node.accessibilityRangeType);
        out.u8(node.accessibilityCollectionKind);
        out.u8(node.accessibilityCollectionSelectionMode);
        out.u8(node.accessibilityCollectionFlags);
        out.u8(0);
        out.f32(node.accessibilityRangeMin);
        out.f32(node.accessibilityRangeMax);
        out.f32(node.accessibilityRangeCurrent);
        out.i32(node.accessibilityCollectionRows);
        out.i32(node.accessibilityCollectionColumns);
        out.i32(node.accessibilityCollectionRow);
        out.i32(node.accessibilityCollectionColumn);
        out.i32(node.accessibilityCollectionRowSpan);
        out.i32(node.accessibilityCollectionColumnSpan);
        out.u8(node.checked ? 1 : 0);
        out.u8(node.numStars);
        out.i32(node.progress);
        out.i32(node.progressMax);
        out.f32(node.rating);
        out.u32(node.accentColor);
        out.u32(node.iconTint);
        out.u32(node.imageTint);
        out.u8(node.scrollAxis);
        out.u8(node.scrollState);
        out.u8(node.viewportOwner);
        out.u8(node.drawerSide);
        out.u8(node.drawerOpen ? 1 : 0);
        out.u8(0);
        out.f32(node.drawerProgress);
        out.f32(node.drawerScrimAlpha);
        out.u32(node.drawerScrimColor);
        out.array(node.scrollViewport);
        out.array(node.scrollContent);
        out.array(node.scrollOffset);
        out.array(node.scrollRange);
        out.u32(node.typedProperties.size());
        for (SceneTypedProperty property : node.typedProperties.values()) {
            out.u16(property.key);
            out.u8(property.type);
            out.u32(property.payload.length);
            out.out.write(property.payload, 0, property.payload.length);
        }
    }

    private static void writeResource(Sink out, SceneResource resource) {
        out.u32(resource.processId);
        out.u32(resource.resourceId);
        out.u32(resource.generation);
        out.u64(resource.contentHash);
        out.u8(resource.kind);
        boolean byHandle = resource.handle != 0 && !resource.hasBytes();
        out.u8(byHandle ? 1 : 0);
        out.u16(0);
        out.i32(resource.dimensions[0]);
        out.i32(resource.dimensions[1]);
        out.f32(resource.density);
        out.u32(resource.colorSpace);
        if (byHandle) {
            out.u32(8);
            out.u64(resource.handle);
            return;
        }
        int length = resource.bytes == null ? 0 : resource.bytesLength;
        out.u32(length);
        if (length > 0) out.out.write(resource.bytes, resource.bytesOffset, length);
    }

    private SceneWriter() {
    }
}
