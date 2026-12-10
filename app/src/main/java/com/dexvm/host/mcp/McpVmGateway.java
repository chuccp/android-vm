package com.dexvm.host.mcp;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.os.Build;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Base64;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;

import com.dexvm.host.HostApplication;
import com.dexvm.host.NativeBridge;
import com.dexvm.host.catalog.ApkCatalog;
import com.dexvm.host.catalog.ApkEntry;
import com.dexvm.host.runtime.GuestSessionGateway;
import com.dexvm.host.scene.GuestSceneView;
import com.dexvm.host.scene.SceneDecoder;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;
import java.util.concurrent.atomic.AtomicReference;

/** ADB-like operations implemented against the live VM session. */
final class McpVmGateway {
    private static final long MAX_SCREENSHOT_PIXELS = 16_000_000L;
    private McpVmGateway() {
    }

    interface Action<T> {
        T run(GuestSessionGateway activity) throws Exception;
    }

    static <T> T call(Action<T> action) throws Exception {
        GuestSessionGateway activity = HostApplication.sessionGateway();
        if (activity == null || activity.isFinishing() || activity.isDestroyed()) {
            throw new IllegalStateException("VM activity is not available");
        }
        if (Thread.currentThread() == activity.getMainLooper().getThread()) {
            return action.run(activity);
        }
        CountDownLatch done = new CountDownLatch(1);
        AtomicReference<T> value = new AtomicReference<>();
        AtomicReference<Throwable> failure = new AtomicReference<>();
        activity.runOnUiThread(() -> {
            try {
                value.set(action.run(activity));
            } catch (Throwable error) {
                failure.set(error);
            } finally {
                done.countDown();
            }
        });
        if (!done.await(30, TimeUnit.SECONDS)) {
            throw new IllegalStateException("VM main thread did not respond");
        }
        Throwable error = failure.get();
        if (error instanceof Exception) throw (Exception) error;
        if (error != null) throw new IllegalStateException(error);
        return value.get();
    }

    static JSONObject status() throws Exception {
        return call(McpVmGateway::statusOnMain);
    }

    static JSONObject screenshot(float scale) throws Exception {
        return call(activity -> screenshotOnMain(activity, scale));
    }

    static JSONObject uiDump(String format, boolean includeInvisible) throws Exception {
        return call(activity ->
                uiDumpOnMain(activity, format, includeInvisible));
    }

    static JSONObject input(JSONObject args) throws Exception {
        String action = args.optString("action", "").toLowerCase(Locale.ROOT);
        boolean gesture = "tap".equals(action) || "swipe".equals(action);
        if (gesture && Looper.myLooper() == Looper.getMainLooper()) {
            throw new IllegalStateException(
                    "gesture completion must be awaited from an MCP worker thread");
        }
        CompletableFuture<Void> completion = gesture ? new CompletableFuture<>() : null;
        JSONObject result = call(
                activity -> inputOnMain(activity, args, completion));
        if (gesture) {
            long duration = Math.max(1, Math.min(60_000, args.optLong("duration_ms", 300)));
            try {
                completion.get(duration + 10_000, TimeUnit.MILLISECONDS);
            } catch (ExecutionException error) {
                Throwable cause = error.getCause();
                if (cause instanceof Exception) throw (Exception) cause;
                throw new IllegalStateException(cause);
            } catch (TimeoutException error) {
                throw new IllegalStateException("input gesture did not complete in time", error);
            }
            result.put("completed", true);
        }
        return result;
    }

    static JSONObject tapUi(JSONObject args) throws Exception {
        return call(activity -> tapUiOnMain(activity, args));
    }

    static JSONObject findUi(JSONObject args) throws Exception {
        return call(activity -> findUiOnMain(activity, args));
    }

    static JSONObject launch(String packageOrName) throws Exception {
        return call(activity -> {
            ApkCatalog catalog = activity.mcpCatalog();
            ApkEntry entry = findPackageOrName(catalog, packageOrName);
            if (entry == null) throw new IllegalArgumentException("package not found: " + packageOrName);
            if (activity.mcpIsRunning()) {
                JSONObject current = statusOnMain(activity);
                JSONObject session = current.getJSONObject("session");
                if (entry.apk.getName().equals(session.optString("apk", ""))) {
                    return new JSONObject()
                            .put("package", entry.packageName)
                            .put("apk", entry.apk.getName())
                            .put("launched", false)
                            .put("already_running", true);
                }
            }
            activity.mcpLaunchApk(entry.apk.getName());
            return new JSONObject()
                    .put("package", entry.packageName)
                    .put("apk", entry.apk.getName())
                    .put("launched", true)
                    .put("already_running", false);
        });
    }

    static JSONObject stop(String packageOrName) throws Exception {
        return call(activity -> {
            JSONObject status = statusOnMain(activity);
            JSONObject session = status.optJSONObject("session");
            String active = session == null ? "" : session.optString("package", "");
            String requested = packageOrName == null ? "" : packageOrName.trim();
            if (!requested.isEmpty() && !requested.equals(active)
                    && !requested.equals(session == null ? "" : session.optString("apk", ""))) {
                throw new IllegalArgumentException("package is not running: " + requested);
            }
            boolean wasRunning = activity.mcpIsRunning();
            activity.mcpStopSession();
            return new JSONObject()
                    .put("package", active)
                    .put("was_running", wasRunning)
                    .put("stop_requested", wasRunning);
        });
    }

    static ApkEntry findPackageOrName(ApkCatalog catalog, String packageOrName) {
        if (packageOrName == null || packageOrName.isEmpty()) return null;
        ApkEntry byPackage = catalog.findByPackage(packageOrName);
        if (byPackage != null) return byPackage;
        String name = new File(packageOrName).getName();
        if (!name.toLowerCase(Locale.ROOT).endsWith(".apk")) name += ".apk";
        File apk = new File(catalog.appsDir(), name);
        if (apk.isFile()) return catalog.entry(apk);
        String lower = packageOrName.toLowerCase(Locale.ROOT);
        for (ApkEntry entry : catalog.scan()) {
            if (entry.label != null && entry.label.toLowerCase(Locale.ROOT).contains(lower)) {
                return entry;
            }
        }
        return null;
    }

    static JSONObject packageJson(ApkEntry entry, boolean active) {
        JSONObject value = new JSONObject();
        try {
            value.put("name", entry.apk.getName())
                    .put("label", entry.label)
                    .put("package", entry.packageName)
                    .put("process", entry.processName)
                    .put("version_name", entry.versionName)
                    .put("version_code", entry.versionCode)
                    .put("uid", entry.uid)
                    .put("path", entry.apk.getAbsolutePath())
                    .put("size", entry.apk.length())
                    .put("active", active);
        } catch (Exception error) {
            throw new IllegalStateException(error);
        }
        return value;
    }

    private static JSONObject statusOnMain(GuestSessionGateway activity) throws Exception {
        String apkPath = activity.mcpActiveApkPath();
        String packageName = activity.mcpActivePackageName();
        String label = activity.mcpActiveLabel();
        String versionName = activity.mcpActiveVersionName();
        long versionCode = activity.mcpActiveVersionCode();
        String apkName = "";
        if (apkPath != null && !apkPath.isEmpty()) {
            apkName = new File(apkPath).getName();
        }
        boolean nativeRunning;
        try {
            nativeRunning = NativeBridge.nativeSessionIsRunning();
        } catch (Throwable ignored) {
            nativeRunning = false;
        }
        String progress = NativeBridge.nativeGetRunProgress();
        if (progress == null) progress = "";
        if (progress.length() > 12_000) {
            progress = progress.substring(progress.length() - 12_000);
        }
        return new JSONObject()
                .put("device", new JSONObject()
                        .put("manufacturer", Build.MANUFACTURER)
                        .put("model", Build.MODEL)
                        .put("release", Build.VERSION.RELEASE)
                        .put("sdk", Build.VERSION.SDK_INT)
                        .put("abi", Build.SUPPORTED_ABIS.length > 0 ? Build.SUPPORTED_ABIS[0] : "")
                        .put("pid", android.os.Process.myPid())
                        .put("vm_version", NativeBridge.nativeVmVersion()))
                .put("session", new JSONObject()
                        .put("running", activity.mcpIsRunning())
                        .put("session_mode", activity.mcpIsSessionMode())
                        .put("guest_available", activity.mcpGuestAvailable())
                        .put("native_session", nativeRunning)
                        .put("apk", apkName)
                        .put("package", packageName)
                        .put("label", label)
                        .put("version_name", versionName)
                        .put("version_code", versionCode)
                        .put("width", activity.mcpGuestWidth())
                        .put("height", activity.mcpGuestHeight())
                        .put("progress", progress));
    }

    private static JSONObject screenshotOnMain(GuestSessionGateway activity, float scale)
            throws Exception {
        View root = activity.mcpGuestRoot();
        int width;
        int height;
        boolean guest;
        if (root != null) {
            width = Math.max(1, activity.mcpGuestWidth());
            height = Math.max(1, activity.mcpGuestHeight());
            guest = true;
        } else {
            root = activity.getWindow().getDecorView();
            width = Math.max(1, root.getWidth());
            height = Math.max(1, root.getHeight());
            guest = false;
        }
        if (root == null || width <= 0 || height <= 0) {
            throw new IllegalStateException("VM display is not ready");
        }
        int outputWidth = Math.max(1, Math.round(width * scale));
        int outputHeight = Math.max(1, Math.round(height * scale));
        if ((long) outputWidth * outputHeight > MAX_SCREENSHOT_PIXELS) {
            throw new IllegalArgumentException(
                    "screenshot would exceed 16 megapixels; use a smaller scale");
        }
        Bitmap bitmap = Bitmap.createBitmap(outputWidth, outputHeight, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        canvas.drawColor(0xFFFFFFFF);
        canvas.scale(outputWidth / (float) width, outputHeight / (float) height);
        root.draw(canvas);
        ByteArrayOutputStream encoded = new ByteArrayOutputStream();
        if (!bitmap.compress(Bitmap.CompressFormat.PNG, 100, encoded)) {
            bitmap.recycle();
            throw new IllegalStateException("PNG encoding failed");
        }
        bitmap.recycle();
        return new JSONObject()
                .put("guest", guest)
                .put("source_width", width)
                .put("source_height", height)
                .put("width", outputWidth)
                .put("height", outputHeight)
                .put("png_base64", Base64.encodeToString(encoded.toByteArray(), Base64.NO_WRAP));
    }

    private static JSONObject uiDumpOnMain(GuestSessionGateway activity, String format,
                                           boolean includeInvisible) throws Exception {
        GuestSceneView scene = activity.mcpSceneView();
        if (scene == null || !scene.hasScene()) {
            throw new IllegalStateException("guest UI is not ready");
        }
        List<SceneDecoder.Node> nodes = scene.snapshotNodes();
        Map<Integer, SceneDecoder.Node> included = new HashMap<>();
        for (SceneDecoder.Node node : nodes) {
            if (includeInvisible || scene.isVisible(node)) included.put(node.objectId(), node);
        }
        List<Integer> roots = new ArrayList<>();
        for (SceneDecoder.Node node : nodes) {
            if (included.containsKey(node.objectId())
                    && !included.containsKey(node.parentId())) {
                roots.add(node.objectId());
            }
        }
        JSONArray array = new JSONArray();
        for (SceneDecoder.Node node : nodes) {
            if (!included.containsKey(node.objectId())) continue;
            JSONArray children = new JSONArray();
            for (SceneDecoder.Node child : scene.childrenOf(node.objectId())) {
                if (included.containsKey(child.objectId())) children.put(child.objectId());
            }
            array.put(nodeJson(node, children));
        }
        String activePackage = activity.mcpActivePackageName();
        JSONObject result = new JSONObject()
                .put("width", activity.mcpGuestWidth())
                .put("height", activity.mcpGuestHeight())
                .put("package", activePackage)
                .put("node_count", array.length())
                .put("nodes", array)
                .put("roots", new JSONArray(roots))
                .put("accessibility", accessibilityRootJson(scene))
                .put("render", new JSONObject()
                        .put("band_count", scene.renderBandCount())
                        .put("surface_proxy_count", scene.surfaceProxyCount())
                        .put("interleaved", scene.renderInterleaved()));
        if ("xml".equals(format)) result.put("xml", xmlDump(array, activePackage));
        return result;
    }

    private static JSONObject accessibilityRootJson(GuestSceneView scene) {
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
            AccessibilityNodeProvider provider = scene.getAccessibilityNodeProvider();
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
                            android.graphics.Rect bounds = new android.graphics.Rect();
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

    private static JSONObject nodeJson(SceneDecoder.Node node,
                                       JSONArray children) throws Exception {
        return new JSONObject()
                .put("object_id", node.objectId())
                .put("parent_id", node.parentId())
                .put("layer_id", node.layerId())
                .put("view_id", node.guestViewId())
                .put("guest_surface_id", node.guestSurfaceId())
                .put("surface_external_active", node.surfaceExternalActive())
                .put("class", nodeKind(node.kind()))
                .put("node_kind", node.kind())
                .put("node_generation", node.generation())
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
                .put("visible", visible(node))
                .put("clickable", flag(node, SceneDecoder.FLAG_CLICKABLE))
                .put("long_clickable", flag(node, SceneDecoder.FLAG_LONG_CLICKABLE))
                .put("focusable", flag(node, SceneDecoder.FLAG_FOCUSABLE))
                .put("focused", flag(node, SceneDecoder.FLAG_FOCUSED))
                .put("enabled", flag(node, SceneDecoder.FLAG_ENABLED))
                .put("checkable", flag(node, SceneDecoder.FLAG_CHECKABLE))
                .put("checked", flag(node, SceneDecoder.FLAG_CHECKED))
                .put("selected", flag(node, SceneDecoder.FLAG_SELECTED))
                .put("accessibility_role", accessibilityRole(node.accessibilityRole()))
                .put("accessibility_importance", node.accessibilityImportance())
                .put("accessibility_live_region", node.accessibilityLiveRegion())
                .put("range", rangeJson(node))
                .put("collection", collectionJson(node))
                .put("overscroll", overscrollJson(node))
                .put("children", children);
    }

    private static Object overscrollJson(SceneDecoder.Node node) throws Exception {
        int[] overscroll = node.overscroll();
        if (overscroll[0] == 0 && overscroll[1] == 0) return JSONObject.NULL;
        return new JSONObject().put("x", overscroll[0]).put("y", overscroll[1]);
    }

    private static String accessibilityRole(int role) {
        switch (role) {
            case SceneDecoder.ROLE_BUTTON: return "button";
            case SceneDecoder.ROLE_CHECK_BOX: return "check_box";
            case SceneDecoder.ROLE_RADIO_BUTTON: return "radio_button";
            case SceneDecoder.ROLE_SWITCH: return "switch";
            case SceneDecoder.ROLE_SEEK_BAR: return "seek_bar";
            case SceneDecoder.ROLE_RATING_BAR: return "rating_bar";
            case SceneDecoder.ROLE_PROGRESS_BAR: return "progress_bar";
            case SceneDecoder.ROLE_LIST: return "list";
            case SceneDecoder.ROLE_GRID: return "grid";
            case SceneDecoder.ROLE_IMAGE: return "image";
            case SceneDecoder.ROLE_EDIT_TEXT: return "edit_text";
            case SceneDecoder.ROLE_TOOLBAR: return "toolbar";
            case SceneDecoder.ROLE_TAB: return "tab";
            default: return "none";
        }
    }

    private static Object rangeJson(SceneDecoder.Node node) throws Exception {
        if (node.accessibilityRangeType() == SceneDecoder.RANGE_NONE) return JSONObject.NULL;
        String type;
        switch (node.accessibilityRangeType()) {
            case SceneDecoder.RANGE_INT: type = "int"; break;
            case SceneDecoder.RANGE_FLOAT: type = "float"; break;
            case SceneDecoder.RANGE_PERCENT: type = "percent"; break;
            default: type = "none";
        }
        return new JSONObject()
                .put("type", type)
                .put("min", node.accessibilityRangeMin())
                .put("max", node.accessibilityRangeMax())
                .put("current", node.accessibilityRangeCurrent());
    }

    private static Object collectionJson(SceneDecoder.Node node) throws Exception {
        boolean collection = node.accessibilityCollectionKind() != SceneDecoder.COLLECTION_NONE
                || node.accessibilityCollectionRowSpan() > 0;
        if (!collection) return JSONObject.NULL;
        JSONObject value = new JSONObject()
                .put("kind", node.accessibilityCollectionKind() == SceneDecoder.COLLECTION_GRID
                        ? "grid" : node.accessibilityCollectionKind() == SceneDecoder.COLLECTION_LIST
                        ? "list" : "none")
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
                    .put("item_column_span", node.accessibilityCollectionColumnSpan())
                    .put("item_heading",
                            (node.accessibilityCollectionFlags() & 2) != 0);
        }
        return value;
    }

    private static String nodeKind(int kind) {
        switch (kind) {
            case SceneDecoder.NODE_GROUP: return "SceneGroup";
            case SceneDecoder.NODE_DRAW: return "SceneDraw";
            case SceneDecoder.NODE_TEXT: return "SceneText";
            case SceneDecoder.NODE_IMAGE: return "SceneImage";
            case SceneDecoder.NODE_SURFACE: return "SceneSurface";
            case SceneDecoder.NODE_EDITABLE: return "SceneEditable";
            case SceneDecoder.NODE_PLUGIN: return "ScenePlugin";
            default: return "SceneNode";
        }
    }

    private static String xmlDump(JSONArray nodes, String packageName) {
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
                index = appendXmlNode(out, node, byId, appended, packageName, 1, index);
            }
        }
        out.append("</hierarchy>\n");
        return out.toString();
    }

    private static int appendXmlNode(StringBuilder out, JSONObject node,
                                     Map<Integer, JSONObject> byId, Set<Integer> appended,
                                     String packageName, int depth, int index) {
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
                .append("\" checked=\"")
                .append(node.optBoolean("checked", false))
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

    private static JSONObject inputOnMain(GuestSessionGateway activity, JSONObject args,
                                          CompletableFuture<Void> completion)
            throws Exception {
        String action = args.optString("action", "").toLowerCase(Locale.ROOT);
        if ("tap".equals(action)) {
            int x = args.optInt("x", Integer.MIN_VALUE);
            int y = args.optInt("y", Integer.MIN_VALUE);
            long duration = Math.max(1, Math.min(60_000, args.optLong("duration_ms", 50)));
            dispatchTap(activity, x, y, duration, completion);
            return new JSONObject().put("action", action).put("x", x).put("y", y)
                    .put("duration_ms", duration).put("dispatched", true);
        }
        if ("swipe".equals(action)) {
            int x1 = requiredInt(args, "x1");
            int y1 = requiredInt(args, "y1");
            int x2 = requiredInt(args, "x2");
            int y2 = requiredInt(args, "y2");
            int duration = Math.max(1, Math.min(60_000, args.optInt("duration_ms", 300)));
            dispatchSwipe(activity, x1, y1, x2, y2, duration, completion);
            return new JSONObject().put("action", action)
                    .put("x1", x1).put("y1", y1).put("x2", x2).put("y2", y2)
                    .put("duration_ms", duration).put("dispatched", true);
        }
        if ("gamepad".equals(action)) {
            float[] axes = new float[64];
            axes[MotionEvent.AXIS_X] = clampAxis(args.optDouble("axis_x", 0.0));
            axes[MotionEvent.AXIS_Y] = clampAxis(args.optDouble("axis_y", 0.0));
            axes[MotionEvent.AXIS_Z] = clampAxis(args.optDouble("axis_z", 0.0));
            axes[MotionEvent.AXIS_RZ] = clampAxis(args.optDouble("axis_rz", 0.0));
            axes[MotionEvent.AXIS_HAT_X] = clampAxis(args.optDouble("hat_x", 0.0));
            axes[MotionEvent.AXIS_HAT_Y] = clampAxis(args.optDouble("hat_y", 0.0));
            long now = SystemClock.uptimeMillis();
            NativeBridge.nativeDispatchGenericMotion(
                    MotionEvent.ACTION_MOVE, now, now, axes, 0,
                    InputDevice.SOURCE_JOYSTICK, 0);
            return new JSONObject().put("action", action)
                    .put("source", InputDevice.SOURCE_JOYSTICK)
                    .put("dispatched", true);
        }
        if ("text".equals(action)) {
            String text = args.optString("text", "").replace("%s", " ");
            int objectId = args.optInt("object_id", 0);
            boolean clear = args.optBoolean("clear", false);
            TextDispatch dispatched = dispatchText(activity, objectId, text, clear);
            return new JSONObject().put("action", action).put("text", text)
                    .put("object_id", dispatched.objectId).put("result", dispatched.status);
        }
        if ("keyevent".equals(action)) {
            int keyCode = parseKeyCode(args.optString("keycode", ""));
            boolean handled = dispatchKey(activity, keyCode);
            return new JSONObject().put("action", action)
                    .put("keycode", KeyEvent.keyCodeToString(keyCode))
                    .put("handled", handled);
        }
        throw new IllegalArgumentException("unsupported input action: " + action);
    }

    private static float clampAxis(double value) {
        return (float) Math.max(-1.0, Math.min(1.0, value));
    }

    private static JSONObject tapUiOnMain(GuestSessionGateway activity, JSONObject args)
            throws Exception {
        GuestSceneView scene = activity.mcpSceneView();
        if (scene == null || !scene.hasScene()) {
            throw new IllegalStateException("guest UI is not ready");
        }
        List<SceneDecoder.Node> nodes = scene.snapshotNodes();
        List<SceneDecoder.Node> matches = matchingNodes(nodes, args, scene);
        int index = Math.max(0, args.optInt("index", 0));
        if (index >= matches.size()) {
            throw new IllegalArgumentException("UI node not found (matches=" + matches.size() + ")");
        }
        SceneDecoder.Node target = nearestClickable(matches.get(index), nodes);
        if (flag(target, SceneDecoder.FLAG_EDITABLE)) {
            NativeBridge.nativeDispatchViewFocus(target.objectId(), true);
        }
        String status = NativeBridge.nativeDispatchViewObjectClick(target.objectId());
        return new JSONObject()
                .put("object_id", target.objectId())
                .put("text", target.text())
                .put("content_description", target.contentDescription())
                .put("bounds", "[" + target.bounds()[0] + "," + target.bounds()[1] + "]["
                        + target.bounds()[2] + "," + target.bounds()[3] + "]")
                .put("matches", matches.size())
                .put("result", status);
    }

    private static JSONObject findUiOnMain(GuestSessionGateway activity, JSONObject args)
            throws Exception {
        GuestSceneView scene = activity.mcpSceneView();
        if (scene == null || !scene.hasScene()) {
            throw new IllegalStateException("guest UI is not ready");
        }
        List<SceneDecoder.Node> nodes = scene.snapshotNodes();
        Set<Integer> ids = new HashSet<>();
        for (SceneDecoder.Node node : nodes) ids.add(node.objectId());
        List<SceneDecoder.Node> matches = matchingNodes(nodes, args, scene);
        int limit = Math.max(1, Math.min(1_000, args.optInt("limit", 100)));
        JSONArray results = new JSONArray();
        for (int i = 0; i < matches.size() && i < limit; i++) {
            SceneDecoder.Node node = matches.get(i);
            JSONArray children = new JSONArray();
            for (SceneDecoder.Node child : scene.childrenOf(node.objectId())) {
                if (ids.contains(child.objectId())) children.put(child.objectId());
            }
            results.put(nodeJson(node, children));
        }
        return new JSONObject()
                .put("match_count", matches.size())
                .put("returned_count", results.length())
                .put("nodes", results);
    }

    private static List<SceneDecoder.Node> matchingNodes(
            List<SceneDecoder.Node> nodes, JSONObject args, GuestSceneView scene) {
        int objectId = args.optInt("object_id", 0);
        String text = args.optString("text", "");
        String description = args.optString("content_description", "");
        String expectedRole = args.optString("role", "");
        boolean contains = args.optBoolean("contains", false);
        List<SceneDecoder.Node> matches = new ArrayList<>();
        if (objectId != 0) {
            for (SceneDecoder.Node node : nodes) {
                if (node.objectId() == objectId) matches.add(node);
            }
            return matches;
        }
        if (text.isEmpty() && description.isEmpty() && expectedRole.isEmpty()) {
            throw new IllegalArgumentException(
                    "object_id, text, content_description, or role is required");
        }
        for (SceneDecoder.Node node : nodes) {
            if (!scene.isVisible(node) || !flag(node, SceneDecoder.FLAG_ENABLED)) continue;
            if (!expectedRole.isEmpty()
                    && !expectedRole.equals(accessibilityRole(node.accessibilityRole()))) {
                continue;
            }
            if (!text.isEmpty() && !matches(node.text(), text, contains)) continue;
            if (!description.isEmpty()
                    && !matches(node.contentDescription(), description, contains)) continue;
            matches.add(node);
        }
        return matches;
    }

    private static boolean matches(String actual, String expected, boolean contains) {
        if (actual == null) return false;
        return contains ? actual.contains(expected) : actual.equals(expected);
    }

    private static boolean visible(SceneDecoder.Node node) {
        return (node.flags() & SceneDecoder.FLAG_VISIBLE) != 0;
    }

    private static boolean flag(SceneDecoder.Node node, int flag) {
        return (node.flags() & flag) != 0;
    }

    private static SceneDecoder.Node nearestClickable(
            SceneDecoder.Node target, List<SceneDecoder.Node> nodes) {
        if (flag(target, SceneDecoder.FLAG_CLICKABLE)) return target;
        Map<Integer, SceneDecoder.Node> byId = new HashMap<>();
        for (SceneDecoder.Node node : nodes) byId.put(node.objectId(), node);
        int parent = target.parentId();
        Set<Integer> seen = new HashSet<>();
        while (parent != 0 && seen.add(parent)) {
            SceneDecoder.Node node = byId.get(parent);
            if (node == null) break;
            if (flag(node, SceneDecoder.FLAG_CLICKABLE)) return node;
            parent = node.parentId();
        }
        return target;
    }

    private static void dispatchTap(GuestSessionGateway activity, int x, int y, long duration,
                                    CompletableFuture<Void> completion) {
        View root = requireGuestRoot(activity);
        requireCoordinates(activity, x, y);
        long down = SystemClock.uptimeMillis();
        MotionEvent press = MotionEvent.obtain(down, down, MotionEvent.ACTION_DOWN, x, y, 0);
        root.dispatchTouchEvent(press);
        press.recycle();
        boolean scheduled = root.postDelayed(() -> {
            try {
                View current = activity.mcpGuestRoot();
                if (current == null) {
                    completion.completeExceptionally(
                            new IllegalStateException("guest display closed during tap"));
                    return;
                }
                long up = SystemClock.uptimeMillis();
                MotionEvent release = MotionEvent.obtain(down, up, MotionEvent.ACTION_UP, x, y, 0);
                current.dispatchTouchEvent(release);
                release.recycle();
                completion.complete(null);
            } catch (Throwable error) {
                completion.completeExceptionally(error);
            }
        }, duration);
        if (!scheduled) {
            completion.completeExceptionally(
                    new IllegalStateException("guest display rejected tap scheduling"));
        }
    }

    private static void dispatchSwipe(GuestSessionGateway activity, int x1, int y1,
                                      int x2, int y2, int duration,
                                      CompletableFuture<Void> completion) {
        View root = requireGuestRoot(activity);
        requireCoordinates(activity, x1, y1);
        requireCoordinates(activity, x2, y2);
        long down = SystemClock.uptimeMillis();
        int steps = Math.max(2, Math.min(60, duration / 16));
        MotionEvent press = MotionEvent.obtain(down, down, MotionEvent.ACTION_DOWN, x1, y1, 0);
        root.dispatchTouchEvent(press);
        press.recycle();
        for (int i = 1; i <= steps; i++) {
            final int step = i;
            boolean scheduled = root.postDelayed(() -> {
                try {
                    View current = activity.mcpGuestRoot();
                    if (current == null) {
                        completion.completeExceptionally(
                                new IllegalStateException("guest display closed during swipe"));
                        return;
                    }
                    float t = step / (float) steps;
                    int x = Math.round(x1 + (x2 - x1) * t);
                    int y = Math.round(y1 + (y2 - y1) * t);
                    long time = down + Math.round(duration * t);
                    MotionEvent move = MotionEvent.obtain(down, time,
                            step == steps ? MotionEvent.ACTION_UP : MotionEvent.ACTION_MOVE,
                            x, y, 0);
                    current.dispatchTouchEvent(move);
                    move.recycle();
                    if (step == steps) completion.complete(null);
                } catch (Throwable error) {
                    completion.completeExceptionally(error);
                }
            }, Math.round(duration * i / (float) steps));
            if (!scheduled) {
                completion.completeExceptionally(
                        new IllegalStateException("guest display rejected swipe scheduling"));
                break;
            }
        }
    }

    private static TextDispatch dispatchText(GuestSessionGateway activity, int objectId,
                                             String text, boolean clear) {
        GuestSceneView scene = activity.mcpSceneView();
        if (scene == null || !scene.hasScene()) {
            throw new IllegalStateException("guest UI is not ready");
        }
        SceneDecoder.Node target = null;
        for (SceneDecoder.Node node : scene.snapshotNodes()) {
            if (objectId != 0 && node.objectId() == objectId) {
                target = node;
                break;
            }
            if (objectId == 0 && flag(node, SceneDecoder.FLAG_FOCUSED)) target = node;
        }
        if (target == null) {
            throw new IllegalStateException(objectId == 0
                    ? "no focused guest input field" : "UI node not found: " + objectId);
        }
        String next = clear ? text : (target.text() == null ? "" : target.text()) + text;
        return new TextDispatch(target.objectId(),
                NativeBridge.nativeDispatchViewText(target.objectId(), next));
    }

    private static final class TextDispatch {
        final int objectId;
        final String status;

        TextDispatch(int objectId, String status) {
            this.objectId = objectId;
            this.status = status;
        }
    }

    private static boolean dispatchKey(GuestSessionGateway activity, int keyCode) {
        long now = SystemClock.uptimeMillis();
        NativeBridge.nativeDispatchKeyEvent(
                KeyEvent.ACTION_DOWN, keyCode, 0, now, now,
                0, -1, 0, InputDevice.SOURCE_KEYBOARD, 0);
        NativeBridge.nativeDispatchKeyEvent(
                KeyEvent.ACTION_UP, keyCode, 0, now, now + 10,
                0, -1, 0, InputDevice.SOURCE_KEYBOARD, 0);
        return true;
    }

    private static int parseKeyCode(String value) {
        String key = value == null ? "" : value.trim().toUpperCase(Locale.ROOT);
        if (key.isEmpty()) throw new IllegalArgumentException("keycode is required");
        if (key.chars().allMatch(Character::isDigit)) {
            try {
                return Integer.parseInt(key);
            } catch (NumberFormatException ignored) {
                // Fall through to the symbolic lookup.
            }
        }
        if (!key.startsWith("KEYCODE_")) key = "KEYCODE_" + key;
        for (java.lang.reflect.Field field : KeyEvent.class.getFields()) {
            if (!field.getName().equals(key)) continue;
            try {
                return field.getInt(null);
            } catch (IllegalAccessException ignored) {
                break;
            }
        }
        throw new IllegalArgumentException("unknown keycode: " + value);
    }

    private static int requiredInt(JSONObject args, String name) {
        if (!args.has(name)) throw new IllegalArgumentException(name + " is required");
        return args.optInt(name, Integer.MIN_VALUE);
    }

    private static View requireGuestRoot(GuestSessionGateway activity) {
        View root = activity.mcpGuestRoot();
        if (root == null || !activity.mcpGuestAvailable()) {
            throw new IllegalStateException("guest display is not ready");
        }
        return root;
    }

    private static void requireCoordinates(GuestSessionGateway activity, int x, int y) {
        if (x < 0 || y < 0 || x >= activity.mcpGuestWidth()
                || y >= activity.mcpGuestHeight()) {
            throw new IllegalArgumentException("coordinate outside guest display "
                    + activity.mcpGuestWidth() + "x" + activity.mcpGuestHeight());
        }
    }
}
