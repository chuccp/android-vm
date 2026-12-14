package com.dexvm.host.scene;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Decodes the versioned, class-agnostic Guest scene protocol. */
public final class SceneDecoder {
    public static final int MAGIC = 0x314e4353; // "SCN1", little endian
    public static final int VERSION = 9;
    static final int MAX_LAYERS = 32;
    static final int MAX_NODES = 200_000;
    static final int MAX_RESOURCES = 200_000;
    static final int MAX_RESOURCE_BYTES = 64 * 1024 * 1024;
    static final int MAX_STRING_BYTES = 1024 * 1024;

    public static final int NODE_GROUP = 1;
    public static final int NODE_DRAW = 2;
    public static final int NODE_TEXT = 3;
    public static final int NODE_IMAGE = 4;
    public static final int NODE_SURFACE = 5;
    public static final int NODE_EDITABLE = 6;
    public static final int NODE_PLUGIN = 7;
    public static final int NODE_HOST_VIEW = 8;

    public static final int FLAG_VISIBLE = 1;
    public static final int FLAG_CLICKABLE = 1 << 1;
    public static final int FLAG_FOCUSABLE = 1 << 2;
    public static final int FLAG_CLIP_TO_BOUNDS = 1 << 3;
    public static final int FLAG_ENABLED = 1 << 4;
    public static final int FLAG_SELECTED = 1 << 5;
    public static final int FLAG_FOCUSED = 1 << 6;
    public static final int FLAG_EDITABLE = 1 << 7;
    public static final int FLAG_LONG_CLICKABLE = 1 << 8;
    public static final int FLAG_CHECKABLE = 1 << 9;
    public static final int FLAG_CHECKED = 1 << 10;

    public static final int ROLE_NONE = 0;
    public static final int ROLE_BUTTON = 1;
    public static final int ROLE_CHECK_BOX = 2;
    public static final int ROLE_RADIO_BUTTON = 3;
    public static final int ROLE_SWITCH = 4;
    public static final int ROLE_SEEK_BAR = 5;
    public static final int ROLE_RATING_BAR = 6;
    public static final int ROLE_PROGRESS_BAR = 7;
    public static final int ROLE_LIST = 8;
    public static final int ROLE_GRID = 9;
    public static final int ROLE_IMAGE = 10;
    public static final int ROLE_EDIT_TEXT = 11;
    public static final int ROLE_TOOLBAR = 12;
    public static final int ROLE_TAB = 13;

    public static final int RANGE_NONE = 0;
    public static final int RANGE_INT = 1;
    public static final int RANGE_FLOAT = 2;
    public static final int RANGE_PERCENT = 3;

    public static final int COLLECTION_NONE = 0;
    public static final int COLLECTION_LIST = 1;
    public static final int COLLECTION_GRID = 2;

    public static final class Layer {
        int layerId;
        int rootId;
        int kind;
        int zOrder;
        float dim;
        int flags;
    }

    public static final class Node {
        int objectId;
        int generation;
        int layerId;
        int parentId;
        int childIndex;
        int guestViewId;
        int guestSurfaceId;
        boolean surfaceExternalActive;
        int hostViewId;
        int kind;
        final int[] bounds = new int[4];
        final float[] matrix = new float[6];
        final int[] clip = new int[4];
        final int[] overscroll = new int[2];
        float alpha;
        float elevation;
        float zOrder;
        int backgroundColor;
        int flags;
        int drawResourceId;
        int imageResourceId;
        int backgroundResourceId;
        int guestImageResource;
        int guestBackgroundResource;
        int imageScaleType;
        int inputType;
        int backgroundTint;
        int textGravity;
        int textMaxLines;
        int textEllipsize;
        int textStyle;
        float letterSpacing;
        float lineSpacingExtra;
        float lineSpacingMultiplier = 1f;
        boolean includeFontPadding = true;
        boolean navIcon;
        boolean hasMenu;
        // 控件状态（选择类叶子控件回灌）
        boolean checked;
        int numStars;
        int progress;
        int progressMax;
        float rating;
        // guest 主题 colorAccent（0 表示未知，宿主保持默认强调色）。
        int accentColor;
        /** Toolbar 溢出图标着色 ARGB（0 = 未下发，宿主用兜底色）。 */
        int iconTint;
        final int[] padding = new int[4];
        int textSpanResourceId;
        String text = "";
        float textSize;
        int textColor;
        String contentDescription = "";
        // 节点类名（scene_protocol 下发）：宿主据此物化真实控件类。
        String className = "";
        // Toolbar 副标题（直装标题下方的灰色小字，即当前 section 名）。
        String subtitle = "";
        int accessibilityRole;
        int accessibilityImportance;
        int accessibilityLiveRegion;
        int accessibilityRangeType;
        float accessibilityRangeMin;
        float accessibilityRangeMax;
        float accessibilityRangeCurrent;
        int accessibilityCollectionKind;
        int accessibilityCollectionSelectionMode;
        int accessibilityCollectionFlags;
        int accessibilityCollectionRows;
        int accessibilityCollectionColumns;
        int accessibilityCollectionRow;
        int accessibilityCollectionColumn;
        int accessibilityCollectionRowSpan;
        int accessibilityCollectionColumnSpan;

        public int objectId() {
            return objectId;
        }

        public int generation() {
            return generation;
        }

        public int layerId() {
            return layerId;
        }

        public int parentId() {
            return parentId;
        }

        public int childIndex() {
            return childIndex;
        }

        public int guestViewId() {
            return guestViewId;
        }

        public int guestSurfaceId() {
            return guestSurfaceId;
        }

        public boolean surfaceExternalActive() {
            return surfaceExternalActive;
        }

        public int hostViewId() {
            return hostViewId;
        }

        public int kind() {
            return kind;
        }

        public int[] bounds() {
            return bounds;
        }

        public float[] matrix() {
            return matrix;
        }

        public int[] overscroll() {
            return overscroll;
        }

        public float alpha() {
            return alpha;
        }

        public int flags() {
            return flags;
        }

        public String text() {
            return text;
        }

        public String contentDescription() {
            return contentDescription;
        }

        public String className() {
            return className;
        }

        public int accessibilityRole() {
            return accessibilityRole;
        }

        public int accessibilityImportance() {
            return accessibilityImportance;
        }

        public int accessibilityLiveRegion() {
            return accessibilityLiveRegion;
        }

        public int accessibilityRangeType() {
            return accessibilityRangeType;
        }

        public float accessibilityRangeMin() {
            return accessibilityRangeMin;
        }

        public float accessibilityRangeMax() {
            return accessibilityRangeMax;
        }

        public float accessibilityRangeCurrent() {
            return accessibilityRangeCurrent;
        }

        public int accessibilityCollectionKind() {
            return accessibilityCollectionKind;
        }

        public int accessibilityCollectionSelectionMode() {
            return accessibilityCollectionSelectionMode;
        }

        public int accessibilityCollectionFlags() {
            return accessibilityCollectionFlags;
        }

        public int accessibilityCollectionRows() {
            return accessibilityCollectionRows;
        }

        public int accessibilityCollectionColumns() {
            return accessibilityCollectionColumns;
        }

        public int accessibilityCollectionRow() {
            return accessibilityCollectionRow;
        }

        public int accessibilityCollectionColumn() {
            return accessibilityCollectionColumn;
        }

        public int accessibilityCollectionRowSpan() {
            return accessibilityCollectionRowSpan;
        }

        public int accessibilityCollectionColumnSpan() {
            return accessibilityCollectionColumnSpan;
        }
    }

    public static final class Resource {
        int resourceId;
        int generation;
        int kind;
        byte[] bytes;
    }

    public static final class Frame {
        int revision;
        int viewportWidth;
        int viewportHeight;
        final List<Layer> layers = new ArrayList<>();
        final List<Node> nodes = new ArrayList<>();
        final Map<Integer, Resource> resources = new HashMap<>();
    }

    public static final class Patch {
        int baseRevision;
        int revision;
        int viewportWidth;
        int viewportHeight;
        final int[] damage = new int[4];
        final List<int[]> damageRects = new ArrayList<>();
        final List<Layer> layers = new ArrayList<>();
        final List<Node> nodes = new ArrayList<>();
        final List<Integer> removedObjectIds = new ArrayList<>();
        final List<Resource> resources = new ArrayList<>();
        final List<Integer> releasedResourceIds = new ArrayList<>();
    }

    static Frame decode(byte[] bytes) {
        if (bytes == null || bytes.length < 16) return null;
        try {
            ByteBuffer in = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
            if (in.getInt() != MAGIC || in.getShort() != VERSION || in.get() != 1) {
                return null;
            }
            in.get();
            Frame frame = new Frame();
            frame.revision = in.getInt();
            int payloadSize = in.getInt();
            if (payloadSize != in.remaining()) return null;
            frame.viewportWidth = in.getInt();
            frame.viewportHeight = in.getInt();
            readLayers(in, frame.layers);
            readNodes(in, frame.nodes);
            readResources(in, frame.resources);
            return in.hasRemaining() ? null : frame;
        } catch (Throwable ignored) {
            return null;
        }
    }

    static Patch decodePatch(byte[] bytes) {
        if (bytes == null || bytes.length < 16) return null;
        try {
            ByteBuffer in = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
            if (in.getInt() != MAGIC || in.getShort() != VERSION || in.get() != 2) {
                return null;
            }
            in.get();
            Patch patch = new Patch();
            patch.revision = in.getInt();
            int payloadSize = in.getInt();
            if (payloadSize != in.remaining()) return null;
            patch.baseRevision = in.getInt();
            patch.viewportWidth = in.getInt();
            patch.viewportHeight = in.getInt();
            for (int i = 0; i < patch.damage.length; i++) patch.damage[i] = in.getInt();
            int damageCount = checkedCount(in.getInt(), MAX_LAYERS);
            for (int i = 0; i < damageCount; i++) {
                patch.damageRects.add(new int[] {
                        in.getInt(), in.getInt(), in.getInt(), in.getInt()
                });
            }
            readLayers(in, patch.layers);
            readNodes(in, patch.nodes);
            int removedCount = checkedCount(in.getInt(), MAX_NODES);
            for (int i = 0; i < removedCount; i++) patch.removedObjectIds.add(in.getInt());
            Map<Integer, Resource> resources = new HashMap<>();
            readResources(in, resources);
            patch.resources.addAll(resources.values());
            int releasedCount = checkedCount(in.getInt(), MAX_RESOURCES);
            for (int i = 0; i < releasedCount; i++) patch.releasedResourceIds.add(in.getInt());
            return in.hasRemaining() ? null : patch;
        } catch (Throwable ignored) {
            return null;
        }
    }

    static Frame applyPatch(Frame base, Patch patch) {
        if (base == null || patch == null || patch.baseRevision != base.revision) return null;
        Frame next = new Frame();
        next.revision = patch.revision;
        next.viewportWidth = patch.viewportWidth;
        next.viewportHeight = patch.viewportHeight;
        next.layers.addAll(patch.layers);
        next.nodes.addAll(base.nodes);
        next.resources.putAll(base.resources);
        if (!patch.removedObjectIds.isEmpty()) {
            java.util.Set<Integer> removed =
                    new java.util.HashSet<>(patch.removedObjectIds);
            next.nodes.removeIf(node -> removed.contains(node.objectId));
        }
        Map<Integer, Integer> nodeIndex = new HashMap<>();
        for (int i = 0; i < next.nodes.size(); i++) {
            nodeIndex.put(next.nodes.get(i).objectId, i);
        }
        for (Node node : patch.nodes) {
            Integer at = nodeIndex.get(node.objectId);
            if (at == null) {
                nodeIndex.put(node.objectId, next.nodes.size());
                next.nodes.add(node);
            } else {
                next.nodes.set(at, node);
            }
        }
        for (Integer id : patch.releasedResourceIds) next.resources.remove(id);
        for (Resource resource : patch.resources) {
            next.resources.put(resource.resourceId, resource);
        }
        return next;
    }

    private static void readLayers(ByteBuffer in, List<Layer> layers) {
        int layerCount = checkedCount(in.getInt(), MAX_LAYERS);
        for (int i = 0; i < layerCount; i++) {
            Layer layer = new Layer();
            layer.layerId = in.getInt();
            layer.rootId = in.getInt();
            layer.kind = in.get() & 0xFF;
            in.get();
            in.getShort();
            layer.zOrder = in.getInt();
            layer.dim = in.getFloat();
            layer.flags = in.getInt();
            layers.add(layer);
        }
    }

    private static void readNodes(ByteBuffer in, List<Node> nodes) {
        int nodeCount = checkedCount(in.getInt(), MAX_NODES);
        for (int i = 0; i < nodeCount; i++) nodes.add(readNode(in));
    }

    private static Node readNode(ByteBuffer in) {
        Node node = new Node();
        node.objectId = in.getInt();
        node.generation = in.getInt();
        node.layerId = in.getInt();
        node.parentId = in.getInt();
        node.childIndex = in.getInt();
        node.guestViewId = in.getInt();
        node.guestSurfaceId = in.getInt();
        node.kind = in.get() & 0xFF;
        node.surfaceExternalActive = in.get() != 0;
        node.hostViewId = in.getInt();
        for (int j = 0; j < node.bounds.length; j++) node.bounds[j] = in.getInt();
        for (int j = 0; j < node.matrix.length; j++) node.matrix[j] = in.getFloat();
        for (int j = 0; j < node.clip.length; j++) node.clip[j] = in.getInt();
        for (int j = 0; j < node.overscroll.length; j++) node.overscroll[j] = in.getInt();
        node.alpha = in.getFloat();
        node.elevation = in.getFloat();
        node.zOrder = in.getFloat();
        node.backgroundColor = in.getInt();
        node.flags = in.getInt();
        node.drawResourceId = in.getInt();
        node.imageResourceId = in.getInt();
        node.backgroundResourceId = in.getInt();
        node.guestImageResource = in.getInt();
        node.guestBackgroundResource = in.getInt();
        node.imageScaleType = in.getInt();
        node.inputType = in.getInt();
        node.backgroundTint = in.getInt();
        node.textGravity = in.getInt();
        node.textMaxLines = in.getInt();
        node.textEllipsize = in.getInt();
        node.textStyle = in.getInt();
        node.letterSpacing = in.getFloat();
        node.lineSpacingExtra = in.getFloat();
        node.lineSpacingMultiplier = in.getFloat();
        node.includeFontPadding = in.get() != 0;
        // 原 reserved 字节，现承载 Toolbar 导航（汉堡）图标标记。
        node.navIcon = in.get() != 0;
        for (int i = 0; i < 4; i++) node.padding[i] = in.getInt();
        // 原 version 占位：低字节 = Toolbar 是否有菜单项（溢出 ⋮）。
        node.hasMenu = in.getShort() != 0;
        node.textSpanResourceId = in.getInt();
        node.text = readString(in);
        node.textSize = in.getFloat();
        node.textColor = in.getInt();
        node.contentDescription = readString(in);
        node.className = readString(in);
        node.subtitle = readString(in);
        node.accessibilityRole = in.get() & 0xFF;
        node.accessibilityImportance = in.get() & 0xFF;
        node.accessibilityLiveRegion = in.get() & 0xFF;
        node.accessibilityRangeType = in.get() & 0xFF;
        node.accessibilityCollectionKind = in.get() & 0xFF;
        node.accessibilityCollectionSelectionMode = in.get() & 0xFF;
        node.accessibilityCollectionFlags = in.get() & 0xFF;
        in.get();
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
        return node;
    }

    private static void readResources(ByteBuffer in, Map<Integer, Resource> resources) {
        int resourceCount = checkedCount(in.getInt(), MAX_RESOURCES);
        long totalBytes = 0;
        for (int i = 0; i < resourceCount; i++) {
            Resource resource = new Resource();
            resource.resourceId = in.getInt();
            resource.generation = in.getInt();
            resource.kind = in.get() & 0xFF;
            in.get();
            in.getShort();
            int size = checkedLength(in.getInt(), in.remaining(), MAX_RESOURCE_BYTES);
            totalBytes += size;
            if (totalBytes > MAX_RESOURCE_BYTES) {
                throw new IllegalArgumentException("scene resources overflow");
            }
            resource.bytes = new byte[size];
            in.get(resource.bytes);
            resources.put(resource.resourceId, resource);
        }
    }

    private static int checkedCount(int value, int max) {
        if (value < 0 || value > max) throw new IllegalArgumentException("bad scene count");
        return value;
    }

    private static int checkedLength(int value, int remaining, int max) {
        if (value < 0 || value > max || value > remaining) {
            throw new IllegalArgumentException("bad scene length");
        }
        return value;
    }

    private static String readString(ByteBuffer in) {
        int size = checkedLength(in.getInt(), in.remaining(), MAX_STRING_BYTES);
        byte[] bytes = new byte[size];
        in.get(bytes);
        return new String(bytes, StandardCharsets.UTF_8);
    }

    private SceneDecoder() {
    }
}
