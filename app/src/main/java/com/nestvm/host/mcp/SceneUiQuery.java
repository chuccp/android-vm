package com.nestvm.host.mcp;

import android.graphics.Rect;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;

import com.nestvm.host.scene.SceneView;
import com.nestvm.host.scene.SurfaceHostView;
import com.nestvm.host.scene.model.SceneFrame;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** Converts Scene nodes into MCP JSON/XML and resolves UI queries. */
final class SceneUiQuery {
    static JSONObject accessibilityRootJson(SceneView scene) {
        JSONObject result = new JSONObject();
        try {
            result.put("important", scene.getImportantForAccessibility());
            result.put("focusable", scene.isFocusable());
            result.put("shown", scene.isShown());
            result.put("width", scene.getWidth());
            result.put("height", scene.getHeight());
            result.put("query_count", scene.accessibilityQueryCount());
            View parent = (View) scene.getParent();
            result.put("parent_class", parent == null
                    ? "" : parent.getClass().getName());
            result.put("parent_important", parent == null
                    ? -1 : parent.getImportantForAccessibility());
            AccessibilityNodeProvider provider =
                    scene.getAccessibilityNodeProvider();
            result.put("provider", provider != null);
            if (provider != null) {
                AccessibilityNodeInfo root = provider.createAccessibilityNodeInfo(
                        AccessibilityNodeProvider.HOST_VIEW_ID);
                result.put("root", root != null);
                if (root != null) {
                    result.put("root_class", String.valueOf(root.getClassName()));
                    result.put("root_child_count", root.getChildCount());
                    if (root.getChildCount() > 0) {
                        AccessibilityNodeInfo child = root.getChild(0);
                        if (child != null) {
                            Rect bounds = new Rect();
                            child.getBoundsInScreen(bounds);
                            result.put("first_child", new JSONObject()
                                    .put("class", String.valueOf(child.getClassName()))
                                    .put("text", String.valueOf(child.getText()))
                                    .put("visible", child.isVisibleToUser())
                                    .put("bounds", bounds.flattenToString()));
                        }
                    }
                }
            }
        } catch (Throwable ignored) {
            // Keep the Scene dump usable if a vendor accessibility provider fails.
        }
        return result;
    }

    static JSONObject nodeJson(
            SceneNode node, JSONArray children, SceneView scene)
            throws Exception {
        float[] origin = scene.absoluteOrigin(node);
        JSONObject value = new JSONObject()
                .put("object_id", node.objectId())
                .put("process_id", node.processId())
                .put("window_id", node.windowId())
                .put("parent_id", node.parentId())
                .put("layer_id", node.layerId())
                .put("view_id", node.guestViewId())
                .put("guest_surface_id", node.guestSurfaceId())
                .put("surface_external_active", node.surfaceExternalActive())
                .put("host_view_id", node.hostViewId())
                .put("class", nodeKind(node.kind()))
                .put("guest_class", node.className())
                .put("node_kind", node.kind())
                .put("content_kind", node.contentKind())
                .put("draw_resource_id", node.drawResourceId)
                .put("image_resource_id", node.imageResourceId)
                .put("background_resource_id", node.backgroundResourceId)
                .put("guest_background_resource", node.guestBackgroundResource)
                .put("adapter_error", node.adapterError == null
                        ? JSONObject.NULL : node.adapterError)
                .put("render_path",
                        SceneSemantics.renderPathName(node.renderPath()))
                .put("semantic_role",
                        SceneSemantics.semanticRoleName(node.semanticRole()))
                .put("visual_traits", node.visualTraits())
                .put("platform_widget", node.platformWidget())
                .put("node_generation", node.generation())
                .put("progress", node.progress)
                .put("progress_max", node.progressMax)
                .put("alpha", node.alpha())
                .put("matrix", new JSONArray()
                        .put(node.matrix()[0]).put(node.matrix()[1]).put(node.matrix()[2])
                        .put(node.matrix()[3]).put(node.matrix()[4]).put(node.matrix()[5]))
                .put("text", node.text())
                .put("content_description", node.contentDescription())
                .put("bounds", new JSONObject()
                        .put("left", node.bounds()[0])
                        .put("top", node.bounds()[1])
                        .put("right", node.bounds()[2])
                        .put("bottom", node.bounds()[3]))
                .put("bounds_string", "[" + node.bounds()[0] + "," + node.bounds()[1] + "]["
                        + node.bounds()[2] + "," + node.bounds()[3] + "]")
                .put("guest_bounds", new JSONObject()
                        .put("left", node.bounds()[0])
                        .put("top", node.bounds()[1])
                        .put("right", node.bounds()[2])
                        .put("bottom", node.bounds()[3]))
                .put("guest_text", node.text())
                .put("scene_origin_x", origin[0])
                .put("scene_origin_y", origin[1])
                .put("visible", visible(node))
                .put("clickable", flag(node, SceneSemantics.FLAG_CLICKABLE))
                .put("long_clickable", flag(node, SceneSemantics.FLAG_LONG_CLICKABLE))
                .put("focusable", flag(node, SceneSemantics.FLAG_FOCUSABLE))
                .put("focused", flag(node, SceneSemantics.FLAG_FOCUSED))
                .put("enabled", flag(node, SceneSemantics.FLAG_ENABLED))
                .put("checkable", flag(node, SceneSemantics.FLAG_CHECKABLE))
                .put("checked", flag(node, SceneSemantics.FLAG_CHECKED))
                .put("selected", flag(node, SceneSemantics.FLAG_SELECTED))
                .put("selectable", flag(node, SceneSemantics.FLAG_SELECTABLE))
                .put("accessibility_role", accessibilityRole(node.accessibilityRole()))
                .put("accessibility_importance", node.accessibilityImportance())
                .put("accessibility_live_region", node.accessibilityLiveRegion())
                .put("range", rangeJson(node))
                .put("collection", collectionJson(node))
                .put("overscroll", overscrollJson(node))
                .put("scroll", scrollJson(node))
                .put("drawer", drawerJson(node))
                .put("children", children);
        View hostView = scene.hostViewForNode(node.objectId());
        if (hostView != null) {
            int[] location = new int[2];
            hostView.getLocationInWindow(location);
            value.put("host_view", new JSONObject()
                    .put("class", hostView.getClass().getName())
                    .put("x", hostView.getX())
                    .put("y", hostView.getY())
                    .put("width", hostView.getWidth())
                    .put("height", hostView.getHeight())
                    .put("translation_x", hostView.getTranslationX())
                    .put("translation_y", hostView.getTranslationY())
                    .put("visibility", hostView.getVisibility())
                    .put("window_x", location[0])
                    .put("window_y", location[1]));
            if (hostView instanceof SurfaceHostView) {
                SurfaceHostView surface = (SurfaceHostView) hostView;
                value.getJSONObject("host_view")
                        .put("surface_touch_down", surface.touchDownCount())
                        .put("surface_touch_up", surface.touchUpCount());
            }
        }
        applyHostViewSemantics(node, value);
        return value;
    }

    static List<SceneNode> matchingNodes(
            List<SceneNode> nodes, JSONObject args, SceneView scene) {
        int objectId = args.optInt("object_id", 0);
        String text = args.optString("text", "");
        String description = args.optString("content_description", "");
        String expectedRole = args.optString("role", "");
        boolean contains = args.optBoolean("contains", false);
        List<SceneNode> matches = new ArrayList<>();
        if (objectId != 0) {
            for (SceneNode node : nodes) {
                if (node.objectId() == objectId) matches.add(node);
            }
            return matches;
        }
        if (text.isEmpty() && description.isEmpty() && expectedRole.isEmpty()) {
            throw new IllegalArgumentException(
                    "object_id, text, content_description, or role is required");
        }
        for (SceneNode node : nodes) {
            if (!scene.isVisible(node) || !flag(node, SceneSemantics.FLAG_ENABLED)) continue;
            if (!expectedRole.isEmpty()
                    && !expectedRole.equals(
                            accessibilityRole(node.accessibilityRole()))) {
                continue;
            }
            if (!text.isEmpty() && !matches(node.text(), text, contains)) continue;
            if (!description.isEmpty()
                    && !matches(node.contentDescription(), description, contains)) continue;
            matches.add(node);
        }
        return matches;
    }

    static SceneNode nearestClickable(
            SceneNode target, List<SceneNode> nodes) {
        if (flag(target, SceneSemantics.FLAG_CLICKABLE)) return target;
        Map<Integer, SceneNode> byId = new HashMap<>();
        for (SceneNode node : nodes) byId.put(node.objectId(), node);
        int parent = target.parentId();
        Set<Integer> seen = new HashSet<>();
        while (parent != -1 && seen.add(parent)) {
            SceneNode node = byId.get(parent);
            if (node == null) break;
            if (flag(node, SceneSemantics.FLAG_CLICKABLE)) return node;
            parent = node.parentId();
        }
        return target;
    }

    static String xmlDump(JSONArray nodes, String packageName) {
        StringBuilder out = new StringBuilder(4096);
        out.append("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n")
                .append("<hierarchy rotation=\"0\">\n");
        Map<Integer, JSONObject> byId = new HashMap<>();
        List<JSONObject> ordered = new ArrayList<>();
        for (int i = 0; i < nodes.length(); i++) {
            JSONObject node = nodes.optJSONObject(i);
            if (node == null) continue;
            byId.put(node.optInt("object_id", 0), node);
            ordered.add(node);
        }
        Set<Integer> appended = new HashSet<>();
        int index = 0;
        for (JSONObject node : ordered) {
            int parent = node.optInt("parent_id", 0);
            if (!byId.containsKey(parent)) {
                index = appendXmlNode(
                        out, node, byId, appended, packageName, 1, index);
            }
        }
        out.append("</hierarchy>\n");
        return out.toString();
    }

    static boolean visible(SceneNode node) {
        return (node.flags() & SceneSemantics.FLAG_VISIBLE) != 0;
    }

    static boolean flag(SceneNode node, int flag) {
        return (node.flags() & flag) != 0;
    }

    static String accessibilityRole(int role) {
        switch (role) {
            case SceneSemantics.ROLE_BUTTON: return "button";
            case SceneSemantics.ROLE_CHECK_BOX: return "check_box";
            case SceneSemantics.ROLE_RADIO_BUTTON: return "radio_button";
            case SceneSemantics.ROLE_SWITCH: return "switch";
            case SceneSemantics.ROLE_SEEK_BAR: return "seek_bar";
            case SceneSemantics.ROLE_RATING_BAR: return "rating_bar";
            case SceneSemantics.ROLE_PROGRESS_BAR: return "progress_bar";
            case SceneSemantics.ROLE_LIST: return "list";
            case SceneSemantics.ROLE_GRID: return "grid";
            case SceneSemantics.ROLE_IMAGE: return "image";
            case SceneSemantics.ROLE_EDIT_TEXT: return "edit_text";
            case SceneSemantics.ROLE_TOOLBAR: return "toolbar";
            case SceneSemantics.ROLE_TAB: return "tab";
            default: return "none";
        }
    }

    private static Object overscrollJson(SceneNode node) throws Exception {
        int[] overscroll = node.overscroll();
        if (overscroll[0] == 0 && overscroll[1] == 0) return JSONObject.NULL;
        return new JSONObject().put("x", overscroll[0]).put("y", overscroll[1]);
    }

    private static Object scrollJson(SceneNode node) throws Exception {
        if (node.scrollAxis() == SceneSemantics.SCROLL_AXIS_NONE) {
            return JSONObject.NULL;
        }
        return new JSONObject()
                .put("axis", node.scrollAxis() == SceneSemantics.SCROLL_AXIS_HORIZONTAL
                        ? "horizontal" : "vertical")
                .put("viewport", new JSONArray()
                        .put(node.scrollViewport[0]).put(node.scrollViewport[1]))
                .put("content", new JSONArray()
                        .put(node.scrollContent[0]).put(node.scrollContent[1]))
                .put("offset", new JSONArray()
                        .put(node.scrollOffset[0]).put(node.scrollOffset[1]))
                .put("range", new JSONArray()
                        .put(node.scrollRange[0]).put(node.scrollRange[1]))
                .put("state", node.scrollState)
                .put("viewport_owner", node.viewportOwner() ==
                        SceneSemantics.VIEWPORT_OWNER_HOST_PLUGIN
                        ? "host_plugin" : "guest_view");
    }

    private static Object drawerJson(SceneNode node) throws Exception {
        if (node.semanticRole() != SceneSemantics.SCENE_ROLE_DRAWER) {
            return JSONObject.NULL;
        }
        return new JSONObject()
                .put("side", node.drawerSide() == SceneSemantics.DRAWER_SIDE_END
                        ? "end" : "start")
                .put("open", node.drawerOpen())
                .put("progress", node.drawerProgress())
                .put("scrim_color", node.drawerScrimColor)
                .put("scrim_alpha", node.drawerScrimAlpha);
    }

    private static Object rangeJson(SceneNode node) throws Exception {
        if (node.accessibilityRangeType() == SceneSemantics.RANGE_NONE) {
            return JSONObject.NULL;
        }
        String type;
        switch (node.accessibilityRangeType()) {
            case SceneSemantics.RANGE_INT: type = "int"; break;
            case SceneSemantics.RANGE_FLOAT: type = "float"; break;
            case SceneSemantics.RANGE_PERCENT: type = "percent"; break;
            default: type = "none";
        }
        return new JSONObject()
                .put("type", type)
                .put("min", node.accessibilityRangeMin())
                .put("max", node.accessibilityRangeMax())
                .put("current", node.accessibilityRangeCurrent());
    }

    private static Object collectionJson(SceneNode node) throws Exception {
        boolean collection =
                node.accessibilityCollectionKind() != SceneSemantics.COLLECTION_NONE
                || node.accessibilityCollectionRowSpan() > 0;
        if (!collection) return JSONObject.NULL;
        JSONObject value = new JSONObject()
                .put("kind", node.accessibilityCollectionKind()
                        == SceneSemantics.COLLECTION_GRID ? "grid"
                        : node.accessibilityCollectionKind()
                                == SceneSemantics.COLLECTION_LIST ? "list" : "none")
                .put("selection_mode", node.accessibilityCollectionSelectionMode());
        if (node.accessibilityCollectionRows() > 0) {
            value.put("rows", node.accessibilityCollectionRows())
                    .put("columns", node.accessibilityCollectionColumns())
                    .put("hierarchical",
                            (node.accessibilityCollectionFlags() & 1) != 0);
        }
        if (node.accessibilityCollectionRowSpan() > 0) {
            value.put("item_row", node.accessibilityCollectionRow())
                    .put("item_row_span", node.accessibilityCollectionRowSpan())
                    .put("item_column", node.accessibilityCollectionColumn())
                    .put("item_column_span",
                            node.accessibilityCollectionColumnSpan())
                    .put("item_heading",
                            (node.accessibilityCollectionFlags() & 2) != 0);
        }
        return value;
    }

    private static void applyHostViewSemantics(
            SceneNode node, JSONObject value) throws Exception {
        if (node.kind() != SceneSemantics.NODE_HOST_VIEW) return;
        View view = null;
        if (view == null) return;
        value.put("class", view.getClass().getName());
        android.view.ViewParent parent = view.getParent();
        value.put("host_parent_id", 0L)
                .put("host_parent_class", parent == null
                        ? "" : parent.getClass().getName());
        if (view instanceof android.widget.TextView) {
            String text = valueOrEmpty(
                    ((android.widget.TextView) view).getText());
            if (!text.isEmpty()) value.put("text", text);
        }
        String description = valueOrEmpty(view.getContentDescription());
        if (!description.isEmpty()) {
            value.put("content_description", description);
        }
        int[] bounds = {
                view.getLeft(), view.getTop(), view.getRight(), view.getBottom()
        };
        value.put("host_x", view.getX())
                .put("host_y", view.getY())
                .put("host_translation_x", view.getTranslationX())
                .put("host_translation_y", view.getTranslationY());
        if (bounds[2] > bounds[0] || bounds[3] > bounds[1]) {
            value.put("bounds", new JSONObject()
                    .put("left", bounds[0])
                    .put("top", bounds[1])
                    .put("right", bounds[2])
                    .put("bottom", bounds[3]))
                    .put("bounds_string", "[" + bounds[0] + "," + bounds[1]
                            + "][" + bounds[2] + "," + bounds[3] + "]");
        }
        value.put("visible", value.optBoolean("visible", false)
                        && view.getVisibility() == View.VISIBLE
                        && view.getAlpha() > 0f)
                .put("clickable",
                        value.optBoolean("clickable", false) || view.isClickable())
                .put("long_clickable",
                        value.optBoolean("long_clickable", false)
                                || view.isLongClickable())
                .put("focusable",
                        value.optBoolean("focusable", false) || view.isFocusable())
                .put("focused",
                        value.optBoolean("focused", false) || view.isFocused())
                .put("enabled",
                        value.optBoolean("enabled", true) && view.isEnabled())
                .put("selected",
                        value.optBoolean("selected", false) || view.isSelected());
        if (view instanceof android.widget.Checkable) {
            android.widget.Checkable checkable = (android.widget.Checkable) view;
            value.put("checkable", true)
                    .put("checked", checkable.isChecked());
        }
    }

    private static String valueOrEmpty(Object value) {
        return value == null ? "" : String.valueOf(value);
    }

    private static String nodeKind(int kind) {
        switch (kind) {
            case SceneSemantics.NODE_GROUP: return "SceneGroup";
            case SceneSemantics.NODE_DRAW: return "SceneDraw";
            case SceneSemantics.NODE_TEXT: return "SceneText";
            case SceneSemantics.NODE_IMAGE: return "SceneImage";
            case SceneSemantics.NODE_SURFACE: return "SceneSurface";
            case SceneSemantics.NODE_EDITABLE: return "SceneEditable";
            case SceneSemantics.NODE_PLUGIN: return "ScenePlugin";
            case SceneSemantics.NODE_HOST_VIEW: return "SceneHostView";
            default: return "SceneNode";
        }
    }

    private static int appendXmlNode(
            StringBuilder out, JSONObject node, Map<Integer, JSONObject> byId,
            Set<Integer> appended, String packageName, int depth, int index) {
        int objectId = node.optInt("object_id", 0);
        if (!appended.add(objectId)) return index;
        StringBuilder indentBuilder = new StringBuilder(depth * 2);
        for (int i = 0; i < depth; i++) indentBuilder.append("  ");
        String indent = indentBuilder.toString();
        String bounds = node.optString("bounds_string", "[0,0][0,0]");
        out.append(indent).append("<node index=\"").append(index++)
                .append("\" text=\"").append(xmlEscape(node.optString("text", "")))
                .append("\" resource-id=\"").append(objectId)
                .append("\" class=\"").append(xmlEscape(node.optString("class", "")))
                .append("\" package=\"").append(xmlEscape(packageName))
                .append("\" content-desc=\"")
                .append(xmlEscape(node.optString("content_description", "")))
                .append("\" checkable=\"").append(node.optBoolean("checkable", false))
                .append("\" checked=\"").append(node.optBoolean("checked", false))
                .append("\" clickable=\"").append(node.optBoolean("clickable", false))
                .append("\" enabled=\"").append(node.optBoolean("enabled", true))
                .append("\" focusable=\"").append(node.optBoolean("focusable", false))
                .append("\" focused=\"").append(node.optBoolean("focused", false))
                .append("\" long-clickable=\"")
                .append(node.optBoolean("long_clickable", false))
                .append("\" selected=\"").append(node.optBoolean("selected", false))
                .append("\" bounds=\"").append(xmlEscape(bounds)).append("\">\n");
        JSONArray children = node.optJSONArray("children");
        if (children != null) {
            for (int i = 0; i < children.length(); i++) {
                JSONObject child = byId.get(children.optInt(i, 0));
                if (child != null) {
                    index = appendXmlNode(out, child, byId, appended,
                            packageName, depth + 1, index);
                }
            }
        }
        out.append(indent).append("</node>\n");
        return index;
    }

    private static String xmlEscape(String value) {
        if (value == null) return "";
        return value.replace("&", "&amp;")
                .replace("\"", "&quot;")
                .replace("<", "&lt;")
                .replace(">", "&gt;");
    }

    private static boolean matches(
            String actual, String expected, boolean contains) {
        if (actual == null) return false;
        return contains ? actual.contains(expected) : actual.equals(expected);
    }

    private SceneUiQuery() {
    }
}
