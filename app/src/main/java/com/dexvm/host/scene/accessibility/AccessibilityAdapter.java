package com.dexvm.host.scene.accessibility;

import android.graphics.Rect;
import android.os.Bundle;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.view.accessibility.AccessibilityEvent;

import com.dexvm.host.scene.GuestSceneView;
import com.dexvm.host.scene.model.SceneFrame;
import com.dexvm.host.scene.model.SceneLayer;
import com.dexvm.host.scene.model.SceneNode;
import com.dexvm.host.scene.model.SceneSemantics;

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
public final class AccessibilityAdapter extends AccessibilityNodeProvider {
    private static final int HOST_VIEW_ID = View.NO_ID;
    private final GuestSceneView sceneView;
    private final View hostView;
    private final Map<Long, Integer> virtualIds = new HashMap<>();
    private final Map<Integer, Long> keys = new HashMap<>();
    private final Map<Integer, Integer> parents = new HashMap<>();
    private int nextVirtualId = 1;
    private int accessibilityFocusedVirtualId = HOST_VIEW_ID;
    private int queryCount;

    public AccessibilityAdapter(GuestSceneView sceneView, View hostView) {
        this.sceneView = sceneView;
        this.hostView = hostView;
    }

    public void refresh() {
        parents.clear();
        SceneFrame frame = sceneView.sceneFrame();
        if (frame == null) {
            virtualIds.clear();
            keys.clear();
            accessibilityFocusedVirtualId = HOST_VIEW_ID;
            return;
        }
        Set<Long> liveKeys = new HashSet<>();
        for (SceneNode node : frame.nodes) {
            liveKeys.add(compoundKey(node.objectId, node.generation));
            int id = virtualId(node.objectId, node.generation);
            if (node.parentId != 0xFFFFFFFF) {
                SceneNode parent = sceneView.node(node.parentId);
                if (parent != null) parents.put(id, virtualId(parent.objectId, parent.generation));
            }
        }
        virtualIds.keySet().removeIf(key -> !liveKeys.contains(key));
        keys.entrySet().removeIf(entry -> !liveKeys.contains(entry.getValue()));
        if (!keys.containsKey(accessibilityFocusedVirtualId)) {
            accessibilityFocusedVirtualId = HOST_VIEW_ID;
        }
        if (accessibilityFocusedVirtualId != HOST_VIEW_ID) {
            SceneNode focused = nodeForVirtualId(accessibilityFocusedVirtualId);
            if (focused == null || !inFocusScope(focused)) {
                accessibilityFocusedVirtualId = HOST_VIEW_ID;
            }
        }
    }

    @Override
    public AccessibilityNodeInfo createAccessibilityNodeInfo(int virtualViewId) {
        queryCount++;
        if (virtualViewId == HOST_VIEW_ID) return hostNode();
        SceneNode node = nodeForVirtualId(virtualViewId);
        if (node == null || !inFocusScope(node)) return null;
        AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(hostView, virtualViewId);
        info.setPackageName(sceneView.getContext().getPackageName());
        info.setClassName(accessibilityClassName(node));
        String text = !node.text.isEmpty() ? node.text : node.contentDescription;
        info.setText(text);
        info.setContentDescription(node.contentDescription);
        info.setEnabled((node.flags & SceneSemantics.FLAG_ENABLED) != 0);
        info.setVisibleToUser(sceneView.isVisible(node));
        info.setImportantForAccessibility(true);
        info.setScreenReaderFocusable(true);
        info.setClickable((node.flags & SceneSemantics.FLAG_CLICKABLE) != 0);
        info.setLongClickable((node.flags & SceneSemantics.FLAG_LONG_CLICKABLE) != 0);
        info.setFocusable((node.flags & SceneSemantics.FLAG_FOCUSABLE) != 0);
        info.setFocused((node.flags & SceneSemantics.FLAG_FOCUSED) != 0);
        info.setSelected((node.flags & SceneSemantics.FLAG_SELECTED) != 0);
        info.setEditable((node.flags & SceneSemantics.FLAG_EDITABLE) != 0);
        info.setCheckable((node.flags & SceneSemantics.FLAG_CHECKABLE) != 0);
        info.setChecked((node.flags & SceneSemantics.FLAG_CHECKED) != 0);
        info.setHeading((node.accessibilityCollectionFlags & 2) != 0);
        info.setScrollable(node.accessibilityCollectionKind != SceneSemantics.COLLECTION_NONE
                || node.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE);
        info.setLiveRegion(node.accessibilityLiveRegion);
        info.setAccessibilityFocused(virtualViewId == accessibilityFocusedVirtualId);
        applyRangeInfo(info, node);
        applyCollectionInfo(info, node);
        if ((node.flags & SceneSemantics.FLAG_CLICKABLE) != 0) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK);
        }
        if ((node.flags & SceneSemantics.FLAG_LONG_CLICKABLE) != 0) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_LONG_CLICK);
        }
        if ((node.flags & SceneSemantics.FLAG_FOCUSABLE) != 0) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_FOCUS);
        }
        if (node.accessibilityRangeType != SceneSemantics.RANGE_NONE) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS);
        }
        if ((node.flags & SceneSemantics.FLAG_EDITABLE) != 0) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_TEXT);
        }
        Rect bounds = screenBounds(node);
        info.setBoundsInParent(new Rect(node.bounds[0], node.bounds[1],
                node.bounds[2], node.bounds[3]));
        info.setBoundsInScreen(bounds);
        int parent = parents.getOrDefault(virtualViewId, HOST_VIEW_ID);
        info.setParent(hostView, parent);
        for (SceneNode child : sceneView.childrenOf(node.objectId)) {
            if (!inFocusScope(child)) continue;
            info.addChild(hostView, virtualId(child.objectId, child.generation));
        }
        info.setSource(hostView, virtualViewId);
        return info;
    }

    public int queryCount() {
        return queryCount;
    }

    /** Stable virtual node id for the current Scene object, if any. */
    public int virtualIdForObject(int objectId) {
        SceneNode node = sceneView.node(objectId);
        if (node == null) return View.NO_ID;
        return virtualId(node.objectId, node.generation);
    }

    @Override
    public AccessibilityNodeInfo findFocus(int focus) {
        SceneFrame frame = sceneView.sceneFrame();
        if (frame == null) return null;
        if (focus == AccessibilityNodeInfo.FOCUS_ACCESSIBILITY &&
                accessibilityFocusedVirtualId != HOST_VIEW_ID) {
            SceneNode focused = nodeForVirtualId(accessibilityFocusedVirtualId);
            return focused != null && inFocusScope(focused)
                    ? createAccessibilityNodeInfo(accessibilityFocusedVirtualId)
                    : null;
        }
        for (SceneNode node : frame.nodes) {
            if ((node.flags & SceneSemantics.FLAG_FOCUSED) != 0
                    && inFocusScope(node)) {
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
        SceneFrame frame = sceneView.sceneFrame();
        if (frame == null) return Collections.emptyList();
        List<AccessibilityNodeInfo> result = new ArrayList<>();
        for (SceneNode node : frame.nodes) {
            if (!inFocusScope(node)) continue;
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
        SceneNode node = nodeForVirtualId(virtualViewId);
        if (node == null) return false;
        if (!inFocusScope(node)) return false;
        if (action == AccessibilityNodeInfo.ACTION_CLICK) {
            return accepted(sceneView.semanticClick(node.objectId));
        }
        if (action == AccessibilityNodeInfo.ACTION_LONG_CLICK) {
            return accepted(sceneView.semanticLongClick(node.objectId));
        }
        if (action == AccessibilityNodeInfo.ACTION_FOCUS) {
            return accepted(sceneView.semanticFocus(node.objectId, true));
        }
        if (action == AccessibilityNodeInfo.ACTION_CLEAR_FOCUS) {
            sceneView.semanticFocus(node.objectId, false);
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
            if (node.accessibilityRole == SceneSemantics.ROLE_RATING_BAR) {
                return accepted(sceneView.semanticRating(
                        node.objectId, Math.round(value * 1000.0f)));
            } else {
                return accepted(sceneView.semanticSeek(
                        node.objectId, Math.round(value), 0));
            }
        }
        if (action == AccessibilityNodeInfo.ACTION_SET_TEXT && arguments != null) {
            CharSequence value = arguments.getCharSequence(
                    AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE);
            if (value == null) return false;
            return accepted(sceneView.semanticText(node.objectId, value.toString()));
        }
        return false;
    }

    /** Focus-scope rejection is reported as a failed accessibility action. */
    private static boolean accepted(String status) {
        return status == null || !status.startsWith("blocked ");
    }

    private static String accessibilityClassName(SceneNode node) {
        switch (node.accessibilityRole) {
            case SceneSemantics.ROLE_BUTTON: return "android.widget.Button";
            case SceneSemantics.ROLE_CHECK_BOX: return "android.widget.CheckBox";
            case SceneSemantics.ROLE_RADIO_BUTTON: return "android.widget.RadioButton";
            case SceneSemantics.ROLE_SWITCH: return "android.widget.Switch";
            case SceneSemantics.ROLE_SEEK_BAR: return "android.widget.SeekBar";
            case SceneSemantics.ROLE_RATING_BAR: return "android.widget.RatingBar";
            case SceneSemantics.ROLE_PROGRESS_BAR: return "android.widget.ProgressBar";
            case SceneSemantics.ROLE_LIST: return "android.widget.ListView";
            case SceneSemantics.ROLE_GRID: return "android.widget.GridView";
            case SceneSemantics.ROLE_IMAGE: return "android.widget.ImageView";
            case SceneSemantics.ROLE_EDIT_TEXT: return "android.widget.EditText";
            case SceneSemantics.ROLE_TOOLBAR: return "android.widget.Toolbar";
            case SceneSemantics.ROLE_TAB: return "android.widget.TabWidget";
            default:
                switch (node.semanticRole) {
                    case SceneSemantics.SCENE_ROLE_TEXT_DISPLAY:
                        return "android.widget.TextView";
                    case SceneSemantics.SCENE_ROLE_TEXT_EDITABLE:
                        return "android.widget.EditText";
                    case SceneSemantics.SCENE_ROLE_ACTION_CLICK:
                        return "android.widget.Button";
                    case SceneSemantics.SCENE_ROLE_TOGGLE:
                        return "android.widget.CheckBox";
                    case SceneSemantics.SCENE_ROLE_CHOICE:
                        return "android.widget.RadioButton";
                    case SceneSemantics.SCENE_ROLE_RANGE:
                        return "android.widget.SeekBar";
                    case SceneSemantics.SCENE_ROLE_COLLECTION:
                        return "android.widget.ListView";
                    case SceneSemantics.SCENE_ROLE_IMAGE:
                        return "android.widget.ImageView";
                    case SceneSemantics.SCENE_ROLE_TOOLBAR:
                        return "android.widget.Toolbar";
                    default:
                        return "android.view.View";
                }
        }
    }

    private static void applyRangeInfo(AccessibilityNodeInfo info, SceneNode node) {
        int rangeType;
        switch (node.accessibilityRangeType) {
            case SceneSemantics.RANGE_INT: rangeType = AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_INT; break;
            case SceneSemantics.RANGE_FLOAT: rangeType = AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT; break;
            case SceneSemantics.RANGE_PERCENT: rangeType = AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_PERCENT; break;
            default: return;
        }
        if (node.accessibilityRangeMax < node.accessibilityRangeMin) return;
        info.setRangeInfo(AccessibilityNodeInfo.RangeInfo.obtain(
                rangeType,
                node.accessibilityRangeMin,
                node.accessibilityRangeMax,
                node.accessibilityRangeCurrent));
    }

    private static void applyCollectionInfo(AccessibilityNodeInfo info, SceneNode node) {
        if (node.accessibilityCollectionKind != SceneSemantics.COLLECTION_NONE &&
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
                    (node.flags & SceneSemantics.FLAG_SELECTED) != 0));
        }
    }

    private AccessibilityNodeInfo hostNode() {
        AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(hostView);
        info.setPackageName(sceneView.getContext().getPackageName());
        info.setClassName("android.view.ViewGroup");
        info.setSource(hostView);
        info.setContentDescription(hostView.getContentDescription());
        info.setEnabled(hostView.isEnabled());
        info.setVisibleToUser(hostView.isShown());
        info.setFocusable(hostView.isFocusable());
        info.setClickable(hostView.isClickable());
        info.setScreenReaderFocusable(true);
        info.setImportantForAccessibility(true);
        info.setPaneTitle("Guest application");
        int[] location = new int[2];
        hostView.getLocationOnScreen(location);
        Rect bounds = new Rect(location[0], location[1],
                location[0] + hostView.getWidth(),
                location[1] + hostView.getHeight());
        info.setBoundsInScreen(bounds);
        info.setBoundsInParent(new Rect(0, 0,
                Math.max(0, hostView.getWidth()),
                Math.max(0, hostView.getHeight())));
        addRootChildren(info);
        return info;
    }

    public void addRootChildren(AccessibilityNodeInfo info) {
        SceneFrame frame = sceneView.sceneFrame();
        if (frame != null) {
            int focusLayer = sceneView.accessibilityFocusLayerId();
            for (SceneLayer layer : frame.layers) {
                if (focusLayer != 0 && layer.layerId != focusLayer) continue;
                SceneNode root = sceneView.node(layer.rootId);
                if (root != null) {
                    info.addChild(hostView, virtualId(root.objectId, root.generation));
                }
            }
        }
    }

    private boolean inFocusScope(SceneNode node) {
        if (node == null) return false;
        int focusLayer = sceneView.accessibilityFocusLayerId();
        return focusLayer == 0 || node.layerId == focusLayer;
    }

    private SceneNode nodeForVirtualId(int virtualId) {
        Long key = keys.get(virtualId);
        if (key == null) return null;
        SceneNode node = sceneView.node((int) (key & 0xFFFFFFFFL));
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
        SceneNode node = nodeForVirtualId(virtualViewId);
        if (node == null) return;
        AccessibilityEvent event = AccessibilityEvent.obtain(eventType);
        event.setPackageName(sceneView.getContext().getPackageName());
        event.setClassName(accessibilityClassName(node));
        event.setSource(hostView, virtualViewId);
        if (hostView.getParent() != null) {
            hostView.getParent().requestSendAccessibilityEvent(hostView, event);
        }
    }

    private Rect screenBounds(SceneNode node) {
        float[] absolute = sceneView.absoluteOrigin(node);
        int offsetX = Math.round(absolute[0]);
        int offsetY = Math.round(absolute[1]);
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
