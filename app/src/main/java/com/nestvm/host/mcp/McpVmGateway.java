package com.nestvm.host.mcp;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.view.PixelCopy;
import android.graphics.Rect;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Base64;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.Window;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import com.nestvm.host.HostApplication;
import com.nestvm.host.NativeBridge;
import com.nestvm.host.catalog.ApkCatalog;
import com.nestvm.host.catalog.ApkEntry;
import com.nestvm.host.runtime.SessionGateway;
import com.nestvm.host.scene.SceneView;
import com.nestvm.host.scene.model.SceneFrame;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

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
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicReference;

/** ADB-like operations implemented against the live VM session. */
final class McpVmGateway {
    private static final long MAX_SCREENSHOT_PIXELS = 16_000_000L;
    private McpVmGateway() {
    }

    interface Action<T> {
        T run(SessionGateway activity) throws Exception;
    }

    static <T> T call(Action<T> action) throws Exception {
        SessionGateway activity = HostApplication.sessionGateway();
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
        if (Thread.currentThread() == Looper.getMainLooper().getThread()) {
            return call(activity -> screenshotOnMain(activity, scale));
        }
        try {
            ScreenshotPlan plan = call(activity -> prepareScreenshot(activity, scale));
            Bitmap captured = captureWindow(plan);
            Bitmap output = Bitmap.createScaledBitmap(
                    captured, plan.outputWidth, plan.outputHeight, true);
            if (output != captured) captured.recycle();
            ByteArrayOutputStream encoded = new ByteArrayOutputStream();
            if (!output.compress(Bitmap.CompressFormat.PNG, 100, encoded)) {
                output.recycle();
                throw new IllegalStateException("PNG encoding failed");
            }
            output.recycle();
            return new JSONObject()
                    .put("guest", plan.guest)
                    .put("source_width", plan.width)
                    .put("source_height", plan.height)
                    .put("width", plan.outputWidth)
                    .put("height", plan.outputHeight)
                    .put("png_base64",
                            Base64.encodeToString(encoded.toByteArray(), Base64.NO_WRAP));
        } catch (Exception pixelCopyError) {
            // PixelCopy 不可用（例如安全窗口/无合成器）时保留原软件绘制兜底。
            return call(activity -> screenshotOnMain(activity, scale));
        }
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

    static JSONObject accessibilityAction(JSONObject args) throws Exception {
        return call(activity -> accessibilityActionOnMain(activity, args));
    }

    static JSONObject launch(String packageOrName) throws Exception {
        return call(activity -> {
            ApkCatalog catalog = activity.mcpCatalog();
            ApkEntry entry = findPackageOrName(catalog, packageOrName);
            if (entry == null) throw new IllegalArgumentException("package not found: " + packageOrName);
            if (activity.mcpIsRunning()) {
                JSONObject current = statusOnMain(activity);
                JSONObject session = current.getJSONObject("session");
                // 宿主 running 标志在启动时置位、靠 onTaskFinished 清；guest 会话
                // 循环自行退出时它不会翻转，于是已死会话会被判成 already_running，
                // 应用永远无法重新拉起（实测高德会话退出后只剩一张冻结旧帧，
                // 只能 force-stop 宿主）。是否真在跑以原生会话存活为准。
                boolean nativeAlive = session.optBoolean("native_session", false);
                if (nativeAlive && entry.apk.getName().equals(session.optString("apk", ""))) {
                    // 已在前台：直接返回；若只是后台驻留（active 包不同），必须走
                    // mcpLaunchApk -> openGuestApp/resumeBackgroundTask 切到前台。
                    String activePackage = activity.mcpActivePackageName();
                    if (entry.packageName.equals(activePackage)) {
                        return new JSONObject()
                                .put("package", entry.packageName)
                                .put("apk", entry.apk.getName())
                                .put("launched", false)
                                .put("already_running", true);
                    }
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

    static JSONObject launchActivity(String packageOrName, String activityClass) throws Exception {
        return call(activity -> {
            ApkCatalog catalog = activity.mcpCatalog();
            ApkEntry entry = findPackageOrName(catalog, packageOrName);
            if (entry == null) throw new IllegalArgumentException("package not found: " + packageOrName);
            if (activity.mcpIsRunning()) {
                throw new IllegalStateException("stop the running app before launching a specific activity");
            }
            String target = activityClass.trim();
            if (target.startsWith(".")) target = entry.packageName + target;
            activity.mcpLaunchApkActivity(entry.apk.getName(), target);
            return new JSONObject()
                    .put("package", entry.packageName)
                    .put("apk", entry.apk.getName())
                    .put("activity", target)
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

    private static JSONObject statusOnMain(SessionGateway activity) throws Exception {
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

    private static final class ScreenshotPlan {
        Window window;
        Rect src;
        int width;
        int height;
        int outputWidth;
        int outputHeight;
        boolean guest;
    }

    /**
     * 截图改为抓取真实窗口合成结果并裁到 Guest root 的可视矩形，避免
     * root.draw(software Canvas) 漏掉硬件绘制的 Host View/Surface。这里只
     * 收集主线程上的窗口与几何信息，PixelCopy 在 MCP worker 上等待回调。
     */
    private static ScreenshotPlan prepareScreenshot(SessionGateway activity, float scale)
            throws Exception {
        View root = activity.mcpGuestRoot();
        Window window = activity.getWindow();
        int width;
        int height;
        boolean guest;
        Rect src = new Rect();
        if (root != null && window != null) {
            width = Math.max(1, activity.mcpGuestWidth());
            height = Math.max(1, activity.mcpGuestHeight());
            guest = true;
            int[] location = new int[2];
            root.getLocationInWindow(location);
            int left = Math.round(location[0]);
            int top = Math.round(location[1]);
            int right = Math.round(location[0] + root.getWidth() * root.getScaleX());
            int bottom = Math.round(location[1] + root.getHeight() * root.getScaleY());
            src.set(left, top, right, bottom);
        } else {
            if (window == null) throw new IllegalStateException("VM display is not ready");
            root = window.getDecorView();
            if (root == null) throw new IllegalStateException("VM display is not ready");
            width = Math.max(1, root.getWidth());
            height = Math.max(1, root.getHeight());
            guest = false;
            src.set(0, 0, width, height);
        }
        if (window == null) {
            throw new IllegalStateException("VM display is not ready");
        }
        View decor = window.getDecorView();
        int windowWidth = decor == null ? 0 : decor.getWidth();
        int windowHeight = decor == null ? 0 : decor.getHeight();
        if (windowWidth > 0 && windowHeight > 0) {
            if (!src.intersect(0, 0, windowWidth, windowHeight)) {
                src.set(0, 0, windowWidth, windowHeight);
            }
        }
        if (src.width() <= 0 || src.height() <= 0) {
            throw new IllegalStateException("VM display is not ready");
        }
        int outputWidth = Math.max(1, Math.round(width * scale));
        int outputHeight = Math.max(1, Math.round(height * scale));
        if ((long) outputWidth * outputHeight > MAX_SCREENSHOT_PIXELS) {
            throw new IllegalArgumentException(
                    "screenshot would exceed 16 megapixels; use a smaller scale");
        }
        ScreenshotPlan plan = new ScreenshotPlan();
        plan.window = window;
        plan.src = src;
        plan.width = width;
        plan.height = height;
        plan.outputWidth = outputWidth;
        plan.outputHeight = outputHeight;
        plan.guest = guest;
        return plan;
    }

    private static Bitmap captureWindow(ScreenshotPlan plan) throws Exception {
        if (plan == null || plan.window == null || plan.src == null) {
            throw new IllegalStateException("screenshot plan unavailable");
        }
        Bitmap captured = Bitmap.createBitmap(
                plan.src.width(), plan.src.height(), Bitmap.Config.ARGB_8888);
        CountDownLatch done = new CountDownLatch(1);
        AtomicInteger result = new AtomicInteger(-1);
        PixelCopy.OnPixelCopyFinishedListener listener = code -> {
            result.set(code);
            done.countDown();
        };
        PixelCopy.request(plan.window, plan.src, captured, listener,
                new Handler(Looper.getMainLooper()));
        if (!done.await(5, TimeUnit.SECONDS)) {
            captured.recycle();
            throw new IllegalStateException("screenshot timed out");
        }
        if (result.get() != PixelCopy.SUCCESS) {
            captured.recycle();
            throw new IllegalStateException("PixelCopy failed: " + result.get());
        }
        return captured;
    }

    private static JSONObject screenshotOnMain(SessionGateway activity, float scale)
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

    private static JSONObject uiDumpOnMain(SessionGateway activity, String format,
                                           boolean includeInvisible) throws Exception {
        SceneView scene = activity.mcpSceneView();
        if (scene == null || !scene.hasScene()) {
            throw new IllegalStateException("guest UI is not ready");
        }
        List<SceneNode> nodes = scene.snapshotNodes();
        Map<Integer, SceneNode> included = new HashMap<>();
        for (SceneNode node : nodes) {
            if (includeInvisible || scene.isVisible(node)) included.put(node.objectId(), node);
        }
        List<Integer> roots = new ArrayList<>();
        for (SceneNode node : nodes) {
            if (included.containsKey(node.objectId())
                    && !included.containsKey(node.parentId())) {
                roots.add(node.objectId());
            }
        }
        JSONArray array = new JSONArray();
        for (SceneNode node : nodes) {
            if (!included.containsKey(node.objectId())) continue;
            JSONArray children = new JSONArray();
            for (SceneNode child : scene.childrenOf(node.objectId())) {
                if (included.containsKey(child.objectId())) children.put(child.objectId());
            }
            array.put(SceneUiQuery.nodeJson(node, children, scene));
        }
        String activePackage = activity.mcpActivePackageName();
        JSONObject result = new JSONObject()
                .put("width", activity.mcpGuestWidth())
                .put("height", activity.mcpGuestHeight())
                .put("package", activePackage)
                .put("node_count", array.length())
                .put("nodes", array)
                .put("roots", new JSONArray(roots))
                .put("accessibility", SceneUiQuery.accessibilityRootJson(scene))
                .put("render", new JSONObject()
                        .put("band_count", scene.renderBandCount())
                        .put("surface_proxy_count", scene.surfaceProxyCount())
                        .put("interleaved", scene.renderInterleaved()));
        if ("xml".equals(format)) {
            result.put("xml", SceneUiQuery.xmlDump(array, activePackage));
        }
        return result;
    }

    private static JSONObject inputOnMain(SessionGateway activity, JSONObject args,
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

    private static JSONObject tapUiOnMain(SessionGateway activity, JSONObject args)
            throws Exception {
        SceneView scene = activity.mcpSceneView();
        if (scene == null || !scene.hasScene()) {
            throw new IllegalStateException("guest UI is not ready");
        }
        List<SceneNode> nodes = scene.snapshotNodes();
        List<SceneNode> matches =
                SceneUiQuery.matchingNodes(nodes, args, scene);
        int index = Math.max(0, args.optInt("index", 0));
        if (index >= matches.size()) {
            throw new IllegalArgumentException("UI node not found (matches=" + matches.size() + ")");
        }
        SceneNode target =
                SceneUiQuery.nearestClickable(matches.get(index), nodes);
        if (SceneUiQuery.flag(target, SceneSemantics.FLAG_EDITABLE)) {
            scene.semanticFocus(target.objectId(), true);
        }
        String status = scene.semanticClick(target.objectId());
        return new JSONObject()
                .put("object_id", target.objectId())
                .put("text", target.text())
                .put("content_description", target.contentDescription())
                .put("bounds", "[" + target.bounds()[0] + "," + target.bounds()[1] + "]["
                        + target.bounds()[2] + "," + target.bounds()[3] + "]")
                .put("matches", matches.size())
                .put("result", status);
    }

    private static JSONObject findUiOnMain(SessionGateway activity, JSONObject args)
            throws Exception {
        SceneView scene = activity.mcpSceneView();
        if (scene == null || !scene.hasScene()) {
            throw new IllegalStateException("guest UI is not ready");
        }
        List<SceneNode> nodes = scene.snapshotNodes();
        Set<Integer> ids = new HashSet<>();
        for (SceneNode node : nodes) ids.add(node.objectId());
        List<SceneNode> matches =
                SceneUiQuery.matchingNodes(nodes, args, scene);
        int limit = Math.max(1, Math.min(1_000, args.optInt("limit", 100)));
        JSONArray results = new JSONArray();
        for (int i = 0; i < matches.size() && i < limit; i++) {
            SceneNode node = matches.get(i);
            JSONArray children = new JSONArray();
            for (SceneNode child : scene.childrenOf(node.objectId())) {
                if (ids.contains(child.objectId())) children.put(child.objectId());
            }
            results.put(SceneUiQuery.nodeJson(node, children, scene));
        }
        return new JSONObject()
                .put("match_count", matches.size())
                .put("returned_count", results.length())
                .put("nodes", results);
    }

    private static JSONObject accessibilityActionOnMain(
            SessionGateway activity, JSONObject args) throws Exception {
        SceneView scene = activity.mcpSceneView();
        if (scene == null || !scene.hasScene()) {
            throw new IllegalStateException("guest UI is not ready");
        }
        List<SceneNode> nodes = scene.snapshotNodes();
        List<SceneNode> matches = SceneUiQuery.matchingNodes(nodes, args, scene);
        int index = Math.max(0, args.optInt("index", 0));
        if (index >= matches.size()) {
            throw new IllegalArgumentException(
                    "UI node not found (matches=" + matches.size() + ")");
        }
        SceneNode target = matches.get(index);
        String actionName = args.optString("action", "click");
        int actionId;
        Bundle arguments = new Bundle();
        switch (actionName) {
            case "click":
                actionId = AccessibilityNodeInfo.ACTION_CLICK;
                break;
            case "long_click":
                actionId = AccessibilityNodeInfo.ACTION_LONG_CLICK;
                break;
            case "focus":
                actionId = AccessibilityNodeInfo.ACTION_FOCUS;
                break;
            case "clear_focus":
                actionId = AccessibilityNodeInfo.ACTION_CLEAR_FOCUS;
                break;
            case "accessibility_focus":
                actionId = AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS;
                break;
            case "clear_accessibility_focus":
                actionId = AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS;
                break;
            case "set_progress": {
                actionId = AccessibilityNodeInfo.AccessibilityAction
                        .ACTION_SET_PROGRESS.getId();
                double value = args.optDouble("value", Double.NaN);
                if (Double.isNaN(value)) {
                    throw new IllegalArgumentException(
                            "set_progress requires a numeric value");
                }
                arguments.putFloat(
                        AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE,
                        (float) value);
                break;
            }
            case "set_text":
                actionId = AccessibilityNodeInfo.ACTION_SET_TEXT;
                arguments.putCharSequence(
                        AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE,
                        args.optString("input_text", ""));
                break;
            default:
                throw new IllegalArgumentException(
                        "unsupported accessibility action: " + actionName);
        }
        AccessibilityNodeProvider provider = scene.getAccessibilityNodeProvider();
        int virtualId = scene.accessibilityVirtualId(target.objectId());
        boolean accepted = provider != null && virtualId != View.NO_ID
                && provider.performAction(virtualId, actionId, arguments);
        return new JSONObject()
                .put("object_id", target.objectId())
                .put("text", target.text())
                .put("content_description", target.contentDescription())
                .put("virtual_id", virtualId)
                .put("action", actionName)
                .put("accepted", accepted);
    }

    private static void dispatchTap(SessionGateway activity, int x, int y, long duration,
                                    CompletableFuture<Void> completion) {
        View root = requireGuestRoot(activity);
        requireCoordinates(activity, x, y);
        android.util.Log.i("NestVmInputDbg", "tap root=" + root.getClass().getName() + " x=" + x + " y=" + y);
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

    private static void dispatchSwipe(SessionGateway activity, int x1, int y1,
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

    private static TextDispatch dispatchText(SessionGateway activity, int objectId,
                                             String text, boolean clear) {
        SceneView scene = activity.mcpSceneView();
        if (scene == null || !scene.hasScene()) {
            throw new IllegalStateException("guest UI is not ready");
        }
        SceneNode target = null;
        for (SceneNode node : scene.snapshotNodes()) {
            if (objectId != 0 && node.objectId() == objectId) {
                target = node;
                break;
            }
            if (objectId == 0
                    && SceneUiQuery.flag(node, SceneSemantics.FLAG_FOCUSED)) {
                target = node;
            }
        }
        if (target == null) {
            throw new IllegalStateException(objectId == 0
                    ? "no focused guest input field" : "UI node not found: " + objectId);
        }
        String next = clear ? text : (target.text() == null ? "" : target.text()) + text;
        return new TextDispatch(target.objectId(),
                scene.semanticText(target.objectId(), next));
    }

    private static final class TextDispatch {
        final int objectId;
        final String status;

        TextDispatch(int objectId, String status) {
            this.objectId = objectId;
            this.status = status;
        }
    }

    private static boolean dispatchKey(SessionGateway activity, int keyCode) {
        if (keyCode == android.view.KeyEvent.KEYCODE_BACK) {
            com.nestvm.host.scene.SceneView scene = activity.mcpSceneView();
            if (scene != null && scene.dismissTopOverlayByBack()) return true;
        }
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

    private static View requireGuestRoot(SessionGateway activity) {
        View root = activity.mcpGuestRoot();
        if (root == null || !activity.mcpGuestAvailable()) {
            throw new IllegalStateException("guest display is not ready");
        }
        return root;
    }

    private static void requireCoordinates(SessionGateway activity, int x, int y) {
        if (x < 0 || y < 0 || x >= activity.mcpGuestWidth()
                || y >= activity.mcpGuestHeight()) {
            throw new IllegalArgumentException("coordinate outside guest display "
                    + activity.mcpGuestWidth() + "x" + activity.mcpGuestHeight());
        }
    }
}
