package com.dexvm.host.scene;

import android.graphics.Rect;
import android.os.Bundle;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.view.accessibility.AccessibilityEvent;

import com.dexvm.host.NativeBridge;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Exposes the Scene semantic tree as virtual accessibility nodes. MCP and
 * accessibility read the same SceneNode fields.
 */
final class GuestAccessibilityBridge extends AccessibilityNodeProvider {
    private static final int HOST_VIEW_ID = View.NO_ID;
    private final GuestSceneView sceneView;
    private final View hostView;
    private final Map<Long, Integer> virtualIds = new HashMap<>();
    private final Map<Integer, Long> keys = new HashMap<>();
    private final Map<Integer, Integer> parents = new HashMap<>();
    private int nextVirtualId = 1;
    private int accessibilityFocusedVirtualId = HOST_VIEW_ID;
    private int queryCount;

    GuestAccessibilityBridge(GuestSceneView sceneView, View hostView) {
        this.sceneView = sceneView;
        this.hostView = hostView;
    }

    void refresh() {
        parents.clear();
        SceneDecoder.Frame frame = sceneView.sceneFrame();
        if (frame == null) {
            virtualIds.clear();
            keys.clear();
            accessibilityFocusedVirtualId = HOST_VIEW_ID;
            return;
        }
        Set<Long> liveKeys = new HashSet<>();
        for (SceneDecoder.Node node : frame.nodes) {
            liveKeys.add(compoundKey(node.objectId, node.generation));
            int id = virtualId(node.objectId, node.generation);
            if (node.parentId != 0xFFFFFFFF) {
                SceneDecoder.Node parent = sceneView.node(node.parentId);
                if (parent != null) parents.put(id, virtualId(parent.objectId, parent.generation));
            }
        }
        virtualIds.keySet().removeIf(key -> !liveKeys.contains(key));
        keys.entrySet().removeIf(entry -> !liveKeys.contains(entry.getValue()));
        if (!keys.containsKey(accessibilityFocusedVirtualId)) {
            accessibilityFocusedVirtualId = HOST_VIEW_ID;
        }
    }

    @Override
    public AccessibilityNodeInfo createAccessibilityNodeInfo(int virtualViewId) {
        queryCount++;
        if (virtualViewId == HOST_VIEW_ID) return hostNode();
        SceneDecoder.Node node = nodeForVirtualId(virtualViewId);
        if (node == null) return null;
        AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(hostView, virtualViewId);
        info.setPackageName(sceneView.getContext().getPackageName());
        info.setClassName(accessibilityClassName(node));
        String text = !node.text.isEmpty() ? node.text : node.contentDescription;
        info.setText(text);
        info.setContentDescription(node.contentDescription);
        info.setEnabled((node.flags & SceneDecoder.FLAG_ENABLED) != 0);
        info.setVisibleToUser(sceneView.isVisible(node));
        info.setImportantForAccessibility(true);
        info.setScreenReaderFocusable(true);
        info.setClickable((node.flags & SceneDecoder.FLAG_CLICKABLE) != 0);
        info.setLongClickable((node.flags & SceneDecoder.FLAG_LONG_CLICKABLE) != 0);
        info.setFocusable((node.flags & SceneDecoder.FLAG_FOCUSABLE) != 0);
        info.setFocused((node.flags & SceneDecoder.FLAG_FOCUSED) != 0);
        info.setSelected((node.flags & SceneDecoder.FLAG_SELECTED) != 0);
        info.setEditable((node.flags & SceneDecoder.FLAG_EDITABLE) != 0);
        info.setCheckable((node.flags & SceneDecoder.FLAG_CHECKABLE) != 0);
        info.setChecked((node.flags & SceneDecoder.FLAG_CHECKED) != 0);
        info.setHeading((node.accessibilityCollectionFlags & 2) != 0);
        info.setScrollable(node.accessibilityCollectionKind != SceneDecoder.COLLECTION_NONE);
        info.setLiveRegion(node.accessibilityLiveRegion);
        info.setAccessibilityFocused(virtualViewId == accessibilityFocusedVirtualId);
        applyRangeInfo(info, node);
        applyCollectionInfo(info, node);
        if ((node.flags & SceneDecoder.FLAG_CLICKABLE) != 0) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK);
        }
        if ((node.flags & SceneDecoder.FLAG_LONG_CLICKABLE) != 0) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_LONG_CLICK);
        }
        if ((node.flags & SceneDecoder.FLAG_FOCUSABLE) != 0) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_FOCUS);
        }
        if (node.accessibilityRangeType != SceneDecoder.RANGE_NONE) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS);
        }
        if ((node.flags & SceneDecoder.FLAG_EDITABLE) != 0) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_TEXT);
        }
        Rect bounds = screenBounds(node);
        info.setBoundsInParent(new Rect(node.bounds[0], node.bounds[1],
                node.bounds[2], node.bounds[3]));
        info.setBoundsInScreen(bounds);
        int parent = parents.getOrDefault(virtualViewId, HOST_VIEW_ID);
        info.setParent(hostView, parent);
        for (SceneDecoder.Node child : sceneView.childrenOf(node.objectId)) {
            info.addChild(hostView, virtualId(child.objectId, child.generation));
        }
        info.setSource(hostView, virtualViewId);
        return info;
    }

    int queryCount() {
        return queryCount;
    }

    @Override
    public AccessibilityNodeInfo findFocus(int focus) {
        SceneDecoder.Frame frame = sceneView.sceneFrame();
        if (frame == null) return null;
        if (focus == AccessibilityNodeInfo.FOCUS_ACCESSIBILITY &&
                accessibilityFocusedVirtualId != HOST_VIEW_ID) {
            return createAccessibilityNodeInfo(accessibilityFocusedVirtualId);
        }
        for (SceneDecoder.Node node : frame.nodes) {
            if ((node.flags & SceneDecoder.FLAG_FOCUSED) != 0) {
                return createAccessibilityNodeInfo(virtualId(node.objectId, node.generation));
            }
        }
        return null;
    }

    @Override
    public List<AccessibilityNodeInfo> findAccessibilityNodeInfosByText(
            String text, int virtualViewId) {
        if (text == null || text.isEmpty()) return Collections.emptyList();
        String query = text.toLowerCase(java.util.Locale.ROOT);
        SceneDecoder.Frame frame = sceneView.sceneFrame();
        if (frame == null) return Collections.emptyList();
        List<AccessibilityNodeInfo> result = new ArrayList<>();
        for (SceneDecoder.Node node : frame.nodes) {
            String value = (node.text + " " + node.contentDescription)
                    .toLowerCase(java.util.Locale.ROOT);
            if (value.contains(query)) {
                AccessibilityNodeInfo info =
                        createAccessibilityNodeInfo(virtualId(node.objectId, node.generation));
                if (info != null) result.add(info);
            }
        }
        return result;
    }

    @Override
    public boolean performAction(int virtualViewId, int action, Bundle arguments) {
        SceneDecoder.Node node = nodeForVirtualId(virtualViewId);
        if (node == null) return false;
        if (action == AccessibilityNodeInfo.ACTION_CLICK) {
            NativeBridge.nativeDispatchViewObjectClick(node.objectId);
            return true;
        }
        if (action == AccessibilityNodeInfo.ACTION_LONG_CLICK) {
            NativeBridge.nativeDispatchViewLongClick(node.objectId);
            return true;
        }
        if (action == AccessibilityNodeInfo.ACTION_FOCUS) {
            NativeBridge.nativeDispatchViewFocus(node.objectId, true);
            return true;
        }
        if (action == AccessibilityNodeInfo.ACTION_CLEAR_FOCUS) {
            NativeBridge.nativeDispatchViewFocus(node.objectId, false);
            return true;
        }
        if (action == AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS) {
            int previous = accessibilityFocusedVirtualId;
            if (previous == virtualViewId) return true;
            accessibilityFocusedVirtualId = virtualViewId;
            if (previous != HOST_VIEW_ID) {
                sendAccessibilityEvent(previous,
                        AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
            }
            sceneView.requestAccessibilityVirtualFocus(virtualViewId);
            sendAccessibilityEvent(virtualViewId,
                    AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED);
            return true;
        }
        if (action == AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS) {
            if (accessibilityFocusedVirtualId == HOST_VIEW_ID) return true;
            int previous = accessibilityFocusedVirtualId;
            accessibilityFocusedVirtualId = HOST_VIEW_ID;
            sendAccessibilityEvent(previous,
                    AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
            return true;
        }
        if (action == AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS.getId()
                && arguments != null) {
            float value = arguments.getFloat(
                    AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE, Float.NaN);
            if (Float.isNaN(value)) return false;
            value = Math.max(node.accessibilityRangeMin,
                    Math.min(node.accessibilityRangeMax, value));
            if (node.accessibilityRole == SceneDecoder.ROLE_RATING_BAR) {
                NativeBridge.nativeDispatchViewRating(
                        node.objectId, Math.round(value * 1000.0f));
            } else {
                NativeBridge.nativeDispatchViewSeek(
                        node.objectId, Math.round(value), 0);
            }
            return true;
        }
        if (action == AccessibilityNodeInfo.ACTION_SET_TEXT && arguments != null) {
            CharSequence value = arguments.getCharSequence(
                    AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE);
            if (value == null) return false;
            NativeBridge.nativeDispatchViewText(node.objectId, value.toString());
            return true;
        }
        return false;
    }

    private static String accessibilityClassName(SceneDecoder.Node node) {
        switch (node.accessibilityRole) {
            case SceneDecoder.ROLE_BUTTON: return "android.widget.Button";
            case SceneDecoder.ROLE_CHECK_BOX: return "android.widget.CheckBox";
            case SceneDecoder.ROLE_RADIO_BUTTON: return "android.widget.RadioButton";
            case SceneDecoder.ROLE_SWITCH: return "android.widget.Switch";
            case SceneDecoder.ROLE_SEEK_BAR: return "android.widget.SeekBar";
            case SceneDecoder.ROLE_RATING_BAR: return "android.widget.RatingBar";
            case SceneDecoder.ROLE_PROGRESS_BAR: return "android.widget.ProgressBar";
            case SceneDecoder.ROLE_LIST: return "android.widget.ListView";
            case SceneDecoder.ROLE_GRID: return "android.widget.GridView";
            case SceneDecoder.ROLE_IMAGE: return "android.widget.ImageView";
            case SceneDecoder.ROLE_EDIT_TEXT: return "android.widget.EditText";
            case SceneDecoder.ROLE_TOOLBAR: return "android.widget.Toolbar";
            case SceneDecoder.ROLE_TAB: return "android.widget.TabWidget";
            default:
                return node.kind == SceneDecoder.NODE_EDITABLE
                        ? "android.widget.EditText" : "android.view.View";
        }
    }

    private static void applyRangeInfo(AccessibilityNodeInfo info, SceneDecoder.Node node) {
        int rangeType;
        switch (node.accessibilityRangeType) {
            case SceneDecoder.RANGE_INT: rangeType = AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_INT; break;
            case SceneDecoder.RANGE_FLOAT: rangeType = AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT; break;
            case SceneDecoder.RANGE_PERCENT: rangeType = AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_PERCENT; break;
            default: return;
        }
        if (node.accessibilityRangeMax < node.accessibilityRangeMin) return;
        info.setRangeInfo(AccessibilityNodeInfo.RangeInfo.obtain(
                rangeType,
                node.accessibilityRangeMin,
                node.accessibilityRangeMax,
                node.accessibilityRangeCurrent));
    }

    private static void applyCollectionInfo(AccessibilityNodeInfo info, SceneDecoder.Node node) {
        if (node.accessibilityCollectionKind != SceneDecoder.COLLECTION_NONE &&
                node.accessibilityCollectionRows > 0 &&
                node.accessibilityCollectionColumns > 0) {
            info.setCollectionInfo(AccessibilityNodeInfo.CollectionInfo.obtain(
                    node.accessibilityCollectionRows,
                    node.accessibilityCollectionColumns,
                    (node.accessibilityCollectionFlags & 1) != 0,
                    node.accessibilityCollectionSelectionMode));
        }
        if (node.accessibilityCollectionRowSpan > 0 &&
                node.accessibilityCollectionColumnSpan > 0) {
            info.setCollectionItemInfo(AccessibilityNodeInfo.CollectionItemInfo.obtain(
                    node.accessibilityCollectionRow,
                    node.accessibilityCollectionRowSpan,
                    node.accessibilityCollectionColumn,
                    node.accessibilityCollectionColumnSpan,
                    (node.accessibilityCollectionFlags & 2) != 0,
                    (node.flags & SceneDecoder.FLAG_SELECTED) != 0));
        }
    }

    private AccessibilityNodeInfo hostNode() {
        AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(hostView);
        info.setPackageName(sceneView.getContext().getPackageName());
        info.setClassName("android.view.ViewGroup");
        info.setSource(hostView);
        info.setImportantForAccessibility(true);
        info.setPaneTitle("Guest application");
        addRootChildren(info);
        return info;
    }

    void addRootChildren(AccessibilityNodeInfo info) {
        SceneDecoder.Frame frame = sceneView.sceneFrame();
        if (frame != null) {
            for (SceneDecoder.Layer layer : frame.layers) {
                SceneDecoder.Node root = sceneView.node(layer.rootId);
                if (root != null) {
                    info.addChild(hostView, virtualId(root.objectId, root.generation));
                }
            }
        }
    }

    private SceneDecoder.Node nodeForVirtualId(int virtualId) {
        Long key = keys.get(virtualId);
        if (key == null) return null;
        SceneDecoder.Node node = sceneView.node((int) (key & 0xFFFFFFFFL));
        if (node == null || node.generation != (int) (key >>> 32)) return null;
        return node;
    }

    private int virtualId(int objectId, int generation) {
        long key = compoundKey(objectId, generation);
        Integer existing = virtualIds.get(key);
        if (existing != null) return existing;
        int id = nextVirtualId++;
        virtualIds.put(key, id);
        keys.put(id, key);
        return id;
    }

    private static long compoundKey(int objectId, int generation) {
        return ((long) generation << 32) | (objectId & 0xFFFFFFFFL);
    }

    private void sendAccessibilityEvent(int virtualViewId, int eventType) {
        SceneDecoder.Node node = nodeForVirtualId(virtualViewId);
        if (node == null) return;
        AccessibilityEvent event = AccessibilityEvent.obtain(eventType);
        event.setPackageName(sceneView.getContext().getPackageName());
        event.setClassName(accessibilityClassName(node));
        event.setSource(hostView, virtualViewId);
        if (hostView.getParent() != null) {
            hostView.getParent().requestSendAccessibilityEvent(hostView, event);
        }
    }

    private Rect screenBounds(SceneDecoder.Node node) {
        int offsetX = 0;
        int offsetY = 0;
        SceneDecoder.Node current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            offsetX += current.bounds[0];
            offsetY += current.bounds[1];
            if (current.parentId == 0xFFFFFFFF) break;
            current = sceneView.node(current.parentId);
        }
        Rect visible = new Rect();
        if (!sceneView.getGlobalVisibleRect(visible) || visible.isEmpty()) {
            int[] location = new int[2];
            sceneView.getLocationOnScreen(location);
            visible.set(location[0], location[1],
                    location[0] + sceneView.getWidth(),
                    location[1] + sceneView.getHeight());
        }
        float scaleX = sceneView.getWidth() <= 0 ? 1f
                : visible.width() / (float) sceneView.getWidth();
        float scaleY = sceneView.getHeight() <= 0 ? 1f
                : visible.height() / (float) sceneView.getHeight();
        int left = visible.left + Math.round(offsetX * scaleX);
        int top = visible.top + Math.round(offsetY * scaleY);
        int right = left + Math.round((node.bounds[2] - node.bounds[0]) * scaleX);
        int bottom = top + Math.round((node.bounds[3] - node.bounds[1]) * scaleY);
        Rect result = new Rect(left, top, right, bottom);
        if (!result.intersect(visible)) result.setEmpty();
        return result;
    }
}
