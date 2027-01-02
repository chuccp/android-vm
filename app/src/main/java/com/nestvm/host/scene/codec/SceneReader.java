package com.nestvm.host.scene.codec;

import com.nestvm.host.scene.model.SceneFrame;
import com.nestvm.host.scene.model.SceneLayer;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.ScenePatch;
import com.nestvm.host.scene.model.SceneResource;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneTypedProperty;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Bounds-checked SCN1 v12 reader. Every malformed input throws; the public
 * SceneCodec turns that into a rejected frame while keeping the prior Scene.
 */
final class SceneReader {
    private static final int HEADER_BYTES = 19;
    private final List<Integer> pendingNodeRefs = new ArrayList<>();
    private final List<Integer> pendingResourceRefs = new ArrayList<>();
    private int headerRevision;

    SceneFrame readFrame(byte[] bytes) {
        return readFrame(bytes, 0, bytes == null ? 0 : bytes.length);
    }

    SceneFrame readFrame(byte[] bytes, int offset, int length) {
        ByteBuffer in = open(bytes, offset, length, 1);
        SceneFrame frame = new SceneFrame();
        frame.revision = headerRevision;
        frame.processId = in.getInt();
        frame.snapshotId = in.getLong();
        frame.frameToken = in.getLong();
        frame.viewportWidth = in.getInt();
        frame.viewportHeight = in.getInt();
        int layerCount = checkedCount(in.getInt(), SceneSemantics.MAX_LAYERS);
        for (int i = 0; i < layerCount; i++) {
            frame.layers.add(readLayer(in));
        }
        int nodeCount = checkedCount(in.getInt(), SceneSemantics.MAX_NODES);
        for (int i = 0; i < nodeCount; i++) {
            frame.nodes.add(readNode(in));
        }
        Map<Integer, SceneResource> resources = readResources(in);
        frame.resources.putAll(resources);
        requireDone(in);
        Set<Integer> nodeIds = new HashSet<>();
        for (SceneNode node : frame.nodes) {
            if (!nodeIds.add(node.objectId)) {
                throw new IllegalArgumentException("duplicate scene node id");
            }
        }
        Set<Integer> layerIds = new HashSet<>();
        for (SceneLayer layer : frame.layers) {
            if (!layerIds.add(layer.layerId)) {
                throw new IllegalArgumentException("duplicate scene layer id");
            }
        }
        for (int id : pendingNodeRefs) {
            if (!nodeIds.contains(id)) {
                throw new IllegalArgumentException("scene node reference missing");
            }
        }
        for (int id : pendingResourceRefs) {
            if (id != 0 && !resources.containsKey(id)) {
                throw new IllegalArgumentException("scene resource reference missing");
            }
        }
        return frame;
    }

    ScenePatch readPatch(byte[] bytes) {
        return readPatch(bytes, 0, bytes == null ? 0 : bytes.length);
    }

    ScenePatch readPatch(byte[] bytes, int offset, int length) {
        ByteBuffer in = open(bytes, offset, length, 2);
        ScenePatch patch = new ScenePatch();
        patch.revision = headerRevision;
        patch.processId = in.getInt();
        patch.baseRevision = in.getInt();
        patch.snapshotId = in.getLong();
        patch.frameToken = in.getLong();
        patch.viewportWidth = in.getInt();
        patch.viewportHeight = in.getInt();
        for (int i = 0; i < patch.damage.length; i++) patch.damage[i] = in.getInt();
        int damageCount = checkedCount(in.getInt(), SceneSemantics.MAX_LAYERS);
        for (int i = 0; i < damageCount; i++) {
            patch.damageRects.add(new int[] {
                    in.getInt(), in.getInt(), in.getInt(), in.getInt()
            });
        }
        int layerCount = checkedCount(in.getInt(), SceneSemantics.MAX_LAYERS);
        for (int i = 0; i < layerCount; i++) patch.layers.add(readLayer(in));
        int nodeCount = checkedCount(in.getInt(), SceneSemantics.MAX_NODES);
        for (int i = 0; i < nodeCount; i++) patch.nodes.add(readNode(in));
        int removedCount = checkedCount(in.getInt(), SceneSemantics.MAX_NODES);
        for (int i = 0; i < removedCount; i++) {
            patch.removedObjectIds.add(in.getInt());
        }
        Map<Integer, SceneResource> resources = readResources(in);
        patch.resources.addAll(resources.values());
        int releasedCount = checkedCount(in.getInt(), SceneSemantics.MAX_RESOURCES);
        for (int i = 0; i < releasedCount; i++) {
            patch.releasedResourceIds.add(in.getInt());
        }
        requireDone(in);
        Set<Integer> nodeIds = new HashSet<>();
        for (SceneNode node : patch.nodes) {
            if (!nodeIds.add(node.objectId)) {
                throw new IllegalArgumentException("duplicate patch node id");
            }
        }
        Set<Integer> layerIds = new HashSet<>();
        for (SceneLayer layer : patch.layers) {
            if (!layerIds.add(layer.layerId)) {
                throw new IllegalArgumentException("duplicate patch layer id");
            }
        }
        Set<Integer> resourceIds = new HashSet<>();
        for (SceneResource resource : patch.resources) {
            if (!resourceIds.add(resource.resourceId)) {
                throw new IllegalArgumentException("duplicate patch resource id");
            }
        }
        return patch;
    }

    private ByteBuffer open(byte[] bytes, int offset, int length, int expectedKind) {
        pendingNodeRefs.clear();
        pendingResourceRefs.clear();
        if (bytes == null || offset < 0 || length < HEADER_BYTES
                || offset > bytes.length - length) {
            throw new IllegalArgumentException("short scene header");
        }
        ByteBuffer in = ByteBuffer.wrap(bytes, offset, length).slice()
                .order(ByteOrder.LITTLE_ENDIAN);
        if (in.getInt() != 0x314E4353) {
            throw new IllegalArgumentException("bad scene magic");
        }
        if ((in.getShort() & 0xFFFF) != SceneSemantics.VERSION) {
            throw new IllegalArgumentException("unsupported scene version");
        }
        if ((in.get() & 0xFF) != expectedKind) {
            throw new IllegalArgumentException("unexpected scene kind");
        }
        in.getInt(); // envelope flags
        headerRevision = in.getInt();
        int payloadSize = in.getInt();
        if (payloadSize != in.remaining()) {
            throw new IllegalArgumentException("scene payload length mismatch");
        }
        return in;
    }

    private void requireDone(ByteBuffer in) {
        if (in.hasRemaining()) {
            throw new IllegalArgumentException("trailing scene payload");
        }
    }

    private SceneLayer readLayer(ByteBuffer in) {
        SceneLayer layer = new SceneLayer();
        layer.layerId = in.getInt();
        layer.windowId = in.getInt();
        layer.rootId = in.getInt();
        layer.kind = in.get() & 0xFF;
        boolean modal = in.get() != 0;
        int outsideTap = in.get() & 0xFF;
        boolean visible = in.get() != 0;
        layer.zOrder = in.getInt();
        layer.dimColor = in.getInt();
        layer.dimAlpha = in.getFloat();
        layer.focusScope = in.getInt();
        for (int i = 0; i < layer.rootCardBounds.length; i++) {
            layer.rootCardBounds[i] = in.getInt();
        }
        layer.transitionProgress = in.getFloat();
        layer.flags = in.getInt();
        if (layer.kind < 1 || layer.kind > 4) {
            throw new IllegalArgumentException("bad scene layer kind");
        }
        if (outsideTap < 0 || outsideTap > 2) {
            throw new IllegalArgumentException("bad scene layer tap policy");
        }
        layer.modal = modal;
        layer.outsideTapPolicy = outsideTap;
        layer.visible = visible;
        return layer;
    }

    private SceneNode readNode(ByteBuffer in) {
        SceneNode node = new SceneNode();
        node.processId = in.getInt();
        node.windowId = in.getInt();
        node.objectId = in.getInt();
        node.generation = in.getInt();
        node.layerId = in.getInt();
        node.parentId = in.getInt();
        node.childIndex = in.getInt();
        node.renderPath = in.get() & 0xFF;
        node.semanticRole = in.get() & 0xFF;
        node.kind = in.get() & 0xFF;
        node.contentKind = in.get() & 0xFF;
        node.surfaceExternalActive = in.get() != 0;
        node.visualTraits = in.getInt();
        node.hostViewId = in.getInt();
        node.guestViewId = in.getInt();
        node.guestSurfaceId = in.getInt();
        if (node.renderPath < 1 || node.renderPath > 3) {
            throw new IllegalArgumentException("bad scene render path");
        }
        if (node.semanticRole < 0 || node.semanticRole > 17) {
            throw new IllegalArgumentException("bad scene semantic role");
        }
        if (node.kind < 1 || node.kind > 8) {
            throw new IllegalArgumentException("bad scene node kind");
        }
        if (node.contentKind < 1 || node.contentKind > 6) {
            throw new IllegalArgumentException("bad scene content kind");
        }
        for (int i = 0; i < node.bounds.length; i++) node.bounds[i] = in.getInt();
        for (int i = 0; i < node.matrix.length; i++) node.matrix[i] = in.getFloat();
        for (int i = 0; i < node.clip.length; i++) node.clip[i] = in.getInt();
        node.zOrder = in.getFloat();
        for (int i = 0; i < node.overscroll.length; i++) {
            node.overscroll[i] = in.getInt();
        }
        node.alpha = in.getFloat();
        node.elevation = in.getFloat();
        node.flags = in.getInt();
        node.backgroundColor = in.getInt();
        node.backgroundTint = in.getInt();
        node.drawResourceId = in.getInt();
        node.imageResourceId = in.getInt();
        node.textSpanResourceId = in.getInt();
        node.backgroundResourceId = in.getInt();
        node.guestImageResource = in.getInt();
        node.guestBackgroundResource = in.getInt();
        node.guestButtonResource = in.getInt();
        for (int i = 0; i < node.compoundDrawableSide.length; i++) {
            node.compoundDrawableSide[i] = in.getInt();
        }
        node.compoundDrawablePadding = in.getInt();
        node.compoundDrawableTint = in.getInt();
        node.imageScaleType = in.getInt();
        node.inputType = in.getInt();
        node.text = readString(in);
        node.textSize = in.getFloat();
        node.textColor = in.getInt();
        node.textGravity = in.getInt();
        node.textMaxLines = in.getInt();
        node.textEllipsize = in.getInt();
        node.textStyle = in.getInt();
        node.letterSpacing = in.getFloat();
        node.lineSpacingExtra = in.getFloat();
        node.lineSpacingMultiplier = in.getFloat();
        node.includeFontPadding = in.get() != 0;
        node.navIcon = in.get() != 0;
        node.hasMenu = in.get() != 0;
        for (int i = 0; i < node.padding.length; i++) node.padding[i] = in.getInt();
        node.contentDescription = readString(in);
        node.subtitle = readString(in);
        node.className = readString(in);
        node.accessibilityRole = in.get() & 0xFF;
        node.accessibilityImportance = in.get() & 0xFF;
        node.accessibilityLiveRegion = in.get() & 0xFF;
        node.accessibilityRangeType = in.get() & 0xFF;
        node.accessibilityCollectionKind = in.get() & 0xFF;
        node.accessibilityCollectionSelectionMode = in.get() & 0xFF;
        node.accessibilityCollectionFlags = in.get() & 0xFF;
        in.get(); // reserved
        node.accessibilityRangeMin = in.getFloat();
        node.accessibilityRangeMax = in.getFloat();
        node.accessibilityRangeCurrent = in.getFloat();
        node.accessibilityCollectionRows = in.getInt();
        node.accessibilityCollectionColumns = in.getInt();
        node.accessibilityCollectionRow = in.getInt();
        node.accessibilityCollectionColumn = in.getInt();
        node.accessibilityCollectionRowSpan = in.getInt();
        node.accessibilityCollectionColumnSpan = in.getInt();
        node.checked = in.get() != 0;
        node.numStars = in.get() & 0xFF;
        node.progress = in.getInt();
        node.progressMax = in.getInt();
        node.rating = in.getFloat();
        node.accentColor = in.getInt();
        node.iconTint = in.getInt();
        node.imageTint = in.getInt();
        node.scrollAxis = in.get() & 0xFF;
        node.scrollState = in.get() & 0xFF;
        node.viewportOwner = in.get() & 0xFF;
        node.drawerSide = in.get() & 0xFF;
        node.drawerOpen = in.get() != 0;
        in.get(); // reserved
        node.drawerProgress = in.getFloat();
        node.drawerScrimAlpha = in.getFloat();
        node.drawerScrimColor = in.getInt();
        for (int i = 0; i < node.scrollViewport.length; i++) {
            node.scrollViewport[i] = in.getInt();
        }
        for (int i = 0; i < node.scrollContent.length; i++) {
            node.scrollContent[i] = in.getInt();
        }
        for (int i = 0; i < node.scrollOffset.length; i++) {
            node.scrollOffset[i] = in.getInt();
        }
        for (int i = 0; i < node.scrollRange.length; i++) {
            node.scrollRange[i] = in.getInt();
        }
        if (node.accessibilityRole > 13) {
            throw new IllegalArgumentException("bad accessibility role");
        }
        if (node.accessibilityRangeType > 3) {
            throw new IllegalArgumentException("bad accessibility range");
        }
        if (node.accessibilityCollectionKind > 2) {
            throw new IllegalArgumentException("bad accessibility collection");
        }
        if (node.scrollAxis > 2) throw new IllegalArgumentException("bad scroll axis");
        if (node.scrollState > 3) throw new IllegalArgumentException("bad scroll state");
        if (node.viewportOwner < 1 || node.viewportOwner > 2) {
            throw new IllegalArgumentException("bad viewport owner");
        }
        if (node.drawerSide < 1 || node.drawerSide > 2) {
            throw new IllegalArgumentException("bad drawer side");
        }
        readProperties(in, node);
        return node;
    }

    private void readProperties(ByteBuffer in, SceneNode node) {
        int count = checkedCount(in.getInt(), SceneSemantics.MAX_PROPERTIES_PER_NODE);
        Set<Integer> seen = new HashSet<>();
        for (int i = 0; i < count; i++) {
            int key = in.getShort() & 0xFFFF;
            int type = in.get() & 0xFF;
            int length = in.getInt();
            int fixedLength = fixedPropertyLength(type);
            if (fixedLength < 0) throw new IllegalArgumentException("bad scene property type");
            if (fixedLength > 0 && length != fixedLength) {
                throw new IllegalArgumentException("bad scene property length");
            }
            if (length < 0 || length > SceneSemantics.MAX_PROPERTY_BYTES
                    || length > in.remaining()) {
                throw new IllegalArgumentException("short scene property payload");
            }
            if (!seen.add(key)) {
                throw new IllegalArgumentException("duplicate scene property key");
            }
            if (length > (2 << 20)) {
                android.util.Log.w("NestVmScene", "huge property key=" + key
                        + " type=" + type + " len=" + length);
            }
            byte[] payload = new byte[length];
            in.get(payload);
            boolean isRef = type == SceneSemantics.PROPERTY_TYPE_NODE_REF
                    || type == SceneSemantics.PROPERTY_TYPE_RESOURCE_REF;
            if (isRef) {
                int id = (payload[0] & 0xFF)
                        | ((payload[1] & 0xFF) << 8)
                        | ((payload[2] & 0xFF) << 16)
                        | ((payload[3] & 0xFF) << 24);
                if (type == SceneSemantics.PROPERTY_TYPE_NODE_REF) {
                    pendingNodeRefs.add(id);
                } else {
                    pendingResourceRefs.add(id);
                }
            }
            if (key == SceneSemantics.PROPERTY_KEY_PLATFORM_WIDGET
                    || key == SceneSemantics.PROPERTY_KEY_OVERLAY_TOKEN
                    || key == SceneSemantics.PROPERTY_KEY_HINT_COLOR
                    || key == SceneSemantics.PROPERTY_KEY_WEBVIEW_SETTINGS
                    || key == SceneSemantics.PROPERTY_KEY_WEBVIEW_TEXT_ZOOM
                    || key == SceneSemantics.PROPERTY_KEY_WEBVIEW_SCRIPT_SEQ
                    || key == SceneSemantics.PROPERTY_KEY_PLATFORM_BACKGROUND
                    || key == SceneSemantics.PROPERTY_KEY_DATE_PICKER_MODE
                    || key == SceneSemantics.PROPERTY_KEY_TIME_PICKER_MODE
                    || key == SceneSemantics.PROPERTY_KEY_THUMB_DRAWABLE_RESOURCE
                    || key == SceneSemantics.PROPERTY_KEY_TRACK_DRAWABLE_RESOURCE
                    || key == SceneSemantics.PROPERTY_KEY_SEARCH_ICONIFIED_BY_DEFAULT
                    || key == SceneSemantics.PROPERTY_KEY_CALENDAR_FIRST_DAY_OF_WEEK
                    || key == SceneSemantics.PROPERTY_KEY_CALENDAR_SHOW_WEEK_NUMBER
                    || key == SceneSemantics.PROPERTY_KEY_CALENDAR_SHOWN_WEEK_COUNT
                    || key == SceneSemantics.PROPERTY_KEY_CALENDAR_SELECTED_WEEK_BG
                    || key == SceneSemantics.PROPERTY_KEY_CALENDAR_FOCUSED_MONTH_COLOR
                    || key == SceneSemantics.PROPERTY_KEY_CALENDAR_UNFOCUSED_MONTH_COLOR
                    || key == SceneSemantics.PROPERTY_KEY_CALENDAR_SELECTED_DATE_BAR
                    || key == SceneSemantics.PROPERTY_KEY_CALENDAR_WEEK_DAY_COLOR) {
                if (type != SceneSemantics.PROPERTY_TYPE_U32) {
                    throw new IllegalArgumentException("scene property type mismatch");
                }
                node.typedProperties.put(key,
                        new SceneTypedProperty(key, type, payload));
            } else if (key == SceneSemantics.PROPERTY_KEY_OVERLAY_DRAW
                    || key == SceneSemantics.PROPERTY_KEY_FOREGROUND_DRAW
                    || key == SceneSemantics.PROPERTY_KEY_FOREGROUND_SPEC) {
                if (type != SceneSemantics.PROPERTY_TYPE_RESOURCE_REF) {
                    throw new IllegalArgumentException("scene property type mismatch");
                }
                node.typedProperties.put(key,
                        new SceneTypedProperty(key, type, payload));
            } else if (key == SceneSemantics.PROPERTY_KEY_HINT_TEXT
                    || key == SceneSemantics.PROPERTY_KEY_CUSTOM_FONT
                    || key == SceneSemantics.PROPERTY_KEY_WEBVIEW_USER_AGENT
                    || key == SceneSemantics.PROPERTY_KEY_WEBVIEW_SCRIPT) {
                if (type != SceneSemantics.PROPERTY_TYPE_STRING_UTF8) {
                    throw new IllegalArgumentException("scene property type mismatch");
                }
                node.typedProperties.put(key,
                        new SceneTypedProperty(key, type, payload));
            }
        }
    }

    private Map<Integer, SceneResource> readResources(ByteBuffer in) {
        int count = checkedCount(in.getInt(), SceneSemantics.MAX_RESOURCES);
        Map<Integer, SceneResource> resources = new HashMap<>();
        long totalBytes = 0;
        for (int i = 0; i < count; i++) {
            SceneResource resource = new SceneResource();
            resource.processId = in.getInt();
            resource.resourceId = in.getInt();
            resource.generation = in.getInt();
            resource.contentHash = in.getLong();
            resource.kind = in.get() & 0xFF;
            int payloadMode = in.get() & 0xFF;
            in.getShort();
            resource.dimensions[0] = in.getInt();
            resource.dimensions[1] = in.getInt();
            resource.density = in.getFloat();
            resource.colorSpace = in.getInt();
            if (resource.kind < 1 || resource.kind > 5) {
                throw new IllegalArgumentException("bad scene resource kind");
            }
            if (payloadMode == 1) {
                // 句柄型负载：只带 8 字节句柄，真实字节由 SceneResourcePayloads 回取。
                int handleLength = checkedLength(in.getInt(), in.remaining(),
                        SceneSemantics.MAX_RESOURCE_BYTES);
                if (handleLength != 8) {
                    throw new IllegalArgumentException("bad scene resource handle");
                }
                resource.handle = in.getLong();
                if (resources.put(resource.resourceId, resource) != null) {
                    throw new IllegalArgumentException("duplicate scene resource id");
                }
                continue;
            }
            if (payloadMode != 0) {
                throw new IllegalArgumentException("bad scene resource payload mode");
            }
            int size = checkedLength(in.getInt(), in.remaining(),
                    SceneSemantics.MAX_RESOURCE_BYTES);
            totalBytes += size;
            if (totalBytes > SceneSemantics.MAX_RESOURCE_BYTES) {
                throw new IllegalArgumentException("scene resources overflow");
            }
            if (size > (2 << 20)) {
                android.util.Log.w("NestVmScene", "huge resource id="
                        + resource.resourceId + " kind=" + resource.kind
                        + " dims=" + resource.dimensions[0] + "x" + resource.dimensions[1]
                        + " size=" + size);
            }
            resource.bytes = in.array();
            resource.bytesOffset = in.arrayOffset() + in.position();
            resource.bytesLength = size;
            in.position(in.position() + size);
            if (resources.put(resource.resourceId, resource) != null) {
                throw new IllegalArgumentException("duplicate scene resource id");
            }
        }
        return resources;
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

    private static int checkedCount(int value, int max) {
        if (value < 0 || value > max) {
            throw new IllegalArgumentException("bad scene count");
        }
        return value;
    }

    private static int checkedLength(int value, int remaining, int max) {
        if (value < 0 || value > max || value > remaining) {
            throw new IllegalArgumentException("bad scene length");
        }
        return value;
    }

    private static String readString(ByteBuffer in) {
        int size = checkedLength(in.getInt(), in.remaining(),
                SceneSemantics.MAX_STRING_BYTES);
        byte[] bytes = new byte[size];
        in.get(bytes);
        return new String(bytes, StandardCharsets.UTF_8);
    }
}
