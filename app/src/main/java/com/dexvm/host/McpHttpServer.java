package com.dexvm.host;

import android.content.Context;
import android.util.Base64;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Device-local Streamable HTTP MCP endpoint.
 *
 * Expose it to a workstation with:
 * adb forward tcp:18765 tcp:18765
 */
final class McpHttpServer {
    static final int PORT = 18765;
    static final String PATH = "/mcp";
    private static final String TAG = "DexVmMcp";
    private static final long MAX_UPLOAD_BYTES = 512L * 1024 * 1024;
    private static McpHttpServer instance;

    private final Context context;
    private final ApkCatalog catalog;
    private final ExecutorService workers = Executors.newCachedThreadPool();
    private final Map<String, UploadedApk> uploads = new ConcurrentHashMap<>();
    private final String sessionId = UUID.randomUUID().toString();
    private volatile ServerSocket socket;
    private volatile boolean running;

    static synchronized void start(Context context) {
        if (instance != null && instance.running) return;
        McpHttpServer server = new McpHttpServer(context.getApplicationContext());
        if (server.startInternal()) instance = server;
    }

    static synchronized void stop() {
        if (instance != null) instance.stopInternal();
        instance = null;
    }

    private McpHttpServer(Context context) {
        this.context = context;
        this.catalog = new ApkCatalog(context);
    }

    private boolean startInternal() {
        try {
            ServerSocket serverSocket = new ServerSocket();
            serverSocket.setReuseAddress(true);
            serverSocket.bind(new InetSocketAddress(
                    InetAddress.getByName("0.0.0.0"), PORT));
            socket = serverSocket;
            running = true;
            Thread accept = new Thread(this::acceptLoop, "dexvm-mcp-http");
            accept.start();
            Log.i(TAG, "MCP HTTP listening on 0.0.0.0:" + PORT + PATH);
            return true;
        } catch (Throwable error) {
            Log.e(TAG, "MCP HTTP start failed", error);
            return false;
        }
    }

    private void stopInternal() {
        running = false;
        try {
            if (socket != null) socket.close();
        } catch (Throwable ignored) {
        }
        socket = null;
        workers.shutdownNow();
    }

    private void acceptLoop() {
        while (running) {
            try {
                Socket client = socket.accept();
                workers.execute(() -> handleClient(client));
            } catch (Throwable error) {
                if (running) Log.w(TAG, "MCP accept failed", error);
            }
        }
    }

    private void handleClient(Socket client) {
        try (Socket ignored = client;
             InputStream rawIn = new BufferedInputStream(client.getInputStream());
             OutputStream rawOut = new BufferedOutputStream(client.getOutputStream())) {
            client.setSoTimeout(120_000);
            String requestLine = readLine(rawIn);
            if (requestLine == null || requestLine.isEmpty()) return;
            String[] first = requestLine.split(" ");
            if (first.length < 2) {
                writeJson(rawOut, 400, new JSONObject().put("error", "bad request"), false);
                return;
            }
            String method = first[0].toUpperCase(Locale.ROOT);
            String target = first[1];
            Map<String, String> headers = readHeaders(rawIn);
            int length = parseLength(headers.get("content-length"));
            if (length < 0 || length > MAX_UPLOAD_BYTES) {
                writeJson(rawOut, 413, new JSONObject().put("error", "payload too large"), false);
                return;
            }

            if ("OPTIONS".equals(method)) {
                writeEmpty(rawOut, 204);
                return;
            }
            if ("GET".equals(method) && "/health".equals(target)) {
                writeJson(rawOut, 200, new JSONObject()
                        .put("ok", true)
                        .put("server", "android-vm")
                        .put("bind_address", "0.0.0.0")
                        .put("port", PORT)
                        .put("mcp", PATH), false);
                return;
            }
            if ("POST".equals(method) && target.startsWith("/upload")) {
                handleUpload(rawIn, rawOut, target, length, headers);
                return;
            }
            if ("POST".equals(method) && (PATH.equals(target)
                    || target.startsWith(PATH + "?"))) {
                byte[] body = readBody(rawIn, length);
                JSONObject request = new JSONObject(new String(body, StandardCharsets.UTF_8));
                JSONObject reply = handleJsonRpc(request);
                boolean sse = acceptsSse(headers.get("accept"));
                if (reply == null) {
                    writeEmpty(rawOut, 202);
                } else {
                    writeJson(rawOut, 200, reply, sse);
                }
                return;
            }
            writeJson(rawOut, 404, new JSONObject().put("error", "not found"), false);
        } catch (Throwable error) {
            Log.w(TAG, "MCP request failed", error);
        }
    }

    private void handleUpload(InputStream in, OutputStream out, String target,
                              int length, Map<String, String> headers) throws Exception {
        String filename = queryParameter(target, "filename");
        if (filename == null) filename = headers.get("x-filename");
        if (filename == null || filename.isEmpty()) filename = "uploaded.apk";
        filename = safeName(filename);
        String id = UUID.randomUUID().toString().replace("-", "");
        File dir = uploadDir();
        File file = new File(dir, id + ".apk");
        try (FileOutputStream stream = new FileOutputStream(file)) {
            copy(in, stream, length);
        }
        uploads.put(id, new UploadedApk(file, filename));
        JSONObject result = new JSONObject()
                .put("upload_id", id)
                .put("filename", filename)
                .put("size", file.length());
        writeJson(out, 200, result, false);
    }

    private JSONObject handleJsonRpc(JSONObject request) throws Exception {
        Object id = request.opt("id");
        String method = request.optString("method", "");
        JSONObject params = request.optJSONObject("params");
        if (params == null) params = new JSONObject();
        try {
            if ("initialize".equals(method)) {
                String version = params.optString("protocolVersion", "2024-11-05");
                return result(id, new JSONObject()
                        .put("protocolVersion", version)
                        .put("capabilities", new JSONObject().put("tools",
                                new JSONObject().put("listChanged", false)))
                        .put("serverInfo", new JSONObject()
                                .put("name", "android-vm")
                                .put("version", "2.0.0"))
                        .put("instructions",
                                "This MCP exposes readable VM automation tools covering "
                                        + "ADB install, app control, input, screenshots, "
                                        + "UI inspection, properties and logs."));
            }
            if ("ping".equals(method)) return result(id, new JSONObject());
            if ("tools/list".equals(method)) {
                return result(id, new JSONObject().put("tools", toolDefinitions()));
            }
            if ("resources/list".equals(method)) {
                return result(id, new JSONObject().put("resources", new JSONArray()));
            }
            if ("prompts/list".equals(method)) {
                return result(id, new JSONObject().put("prompts", new JSONArray()));
            }
            if ("tools/call".equals(method)) {
                String tool = params.optString("name", "");
                JSONObject args = params.optJSONObject("arguments");
                if (args == null) args = new JSONObject();
                ToolResult value = callTool(tool, args);
                return result(id, new JSONObject()
                        .put("content", value.content)
                        .put("isError", value.error));
            }
            if (method.startsWith("notifications/")) return null;
            return rpcError(id, -32601, "method not found: " + method);
        } catch (Throwable error) {
            Log.w(TAG, "MCP tool failed: " + method, error);
            try {
                return result(id, new JSONObject()
                        .put("content", new JSONArray().put(new JSONObject()
                                .put("type", "text")
                                .put("text", error.toString())))
                        .put("isError", true));
            } catch (Throwable ignored) {
                return rpcError(id, -32603, error.toString());
            }
        }
    }

    private ToolResult callTool(String name, JSONObject args) throws Exception {
        if ("device_status".equals(name)) return jsonTool(statusReport());
        if ("list_apps".equals(name)) {
            JSONArray apps = packageList();
            return jsonTool(new JSONObject().put("apps", apps).put("count", apps.length()));
        }
        if ("app_info".equals(name)) return jsonTool(packageInfo(args));
        if ("install_app".equals(name)) return jsonTool(installApp(args));
        if ("uninstall_app".equals(name)) return jsonTool(removeApk(args));
        if ("pull_app".equals(name)) return jsonTool(pullApk(args));
        if ("launch_app".equals(name)) return jsonTool(launchApp(args));
        if ("stop_app".equals(name)) {
            return jsonTool(stopPackage(stringArg(args, "package", "name")));
        }
        if ("input_tap".equals(name)) {
            JSONObject input = new JSONObject()
                    .put("action", "tap")
                    .put("x", integerArg(args, "x"))
                    .put("y", integerArg(args, "y"))
                    .put("duration_ms", args.optLong("duration_ms", 50));
            return jsonTool(McpVmAutomation.input(input));
        }
        if ("input_swipe".equals(name)) {
            JSONObject input = new JSONObject()
                    .put("action", "swipe")
                    .put("x1", integerArg(args, "x1"))
                    .put("y1", integerArg(args, "y1"))
                    .put("x2", integerArg(args, "x2"))
                    .put("y2", integerArg(args, "y2"))
                    .put("duration_ms", args.optInt("duration_ms", 300));
            return jsonTool(McpVmAutomation.input(input));
        }
        if ("input_text".equals(name)) {
            JSONObject input = new JSONObject()
                    .put("action", "text")
                    .put("text", args.optString("text", ""))
                    .put("object_id", args.optInt("object_id", 0))
                    .put("clear", args.optBoolean("clear", false));
            return jsonTool(McpVmAutomation.input(input));
        }
        if ("input_key".equals(name)) {
            JSONObject input = new JSONObject()
                    .put("action", "keyevent")
                    .put("keycode", args.optString("keycode", ""));
            return jsonTool(McpVmAutomation.input(input));
        }
        if ("dump_ui".equals(name)) {
            return jsonTool(McpVmAutomation.uiDump(
                    args.optString("format", "json"),
                    args.optBoolean("include_invisible", false)));
        }
        if ("find_ui".equals(name)) return jsonTool(McpVmAutomation.findUi(args));
        if ("tap_ui".equals(name)) return jsonTool(McpVmAutomation.tapUi(args));
        if ("screenshot".equals(name)) return screenshot(args);
        if ("read_logs".equals(name)) return jsonTool(logcat(args));
        if ("get_properties".equals(name)) return jsonTool(getProps(args));
        if ("wait_for_ui".equals(name)) return jsonTool(waitForUi(args));
        if ("bug_report".equals(name)) return jsonTool(bugReport(args));
        throw new IllegalArgumentException("unknown tool: " + name);
    }

    private JSONObject installApp(JSONObject args) throws Exception {
        String uploadId = args.optString("upload_id", "");
        String base64 = args.optString("apk_base64", "");
        File source;
        String filename;
        if (!uploadId.isEmpty()) {
            UploadedApk upload = uploads.remove(uploadId);
            if (upload == null) throw new IllegalArgumentException("unknown upload_id");
            source = upload.file;
            filename = upload.filename;
        } else if (!base64.isEmpty()) {
            filename = safeName(args.optString("filename", "uploaded.apk"));
            source = new File(uploadDir(), UUID.randomUUID() + ".apk");
            try (FileOutputStream out = new FileOutputStream(source)) {
                out.write(Base64.decode(base64, Base64.DEFAULT));
            }
        } else {
            throw new IllegalArgumentException("upload_id or apk_base64 is required");
        }
        try {
            String replacingPackage = "";
            if (args.optBoolean("replace", false)) {
                try {
                    android.content.pm.PackageInfo archive =
                            context.getPackageManager().getPackageArchiveInfo(
                                    source.getAbsolutePath(), 0);
                    if (archive != null) replacingPackage = archive.packageName;
                } catch (Throwable ignored) {
                }
            }
            ApkCatalog.ImportResult imported = catalog.importFromFile(source, filename);
            if (imported.file == null) throw new IllegalStateException(imported.message);
            if (!replacingPackage.isEmpty()) {
                ApkEntry previous = catalog.findByPackage(replacingPackage);
                if (previous != null && !previous.apk.equals(imported.file)) {
                    JSONObject session = McpVmAutomation.status().getJSONObject("session");
                    if (previous.apk.getName().equals(session.optString("apk", ""))
                            && session.optBoolean("running", false)) {
                        stopPackage(previous.apk.getName());
                    }
                    if (!previous.apk.delete()) {
                        Log.w(TAG, "replace cleanup failed: " + previous.apk);
                    }
                }
            }
            JSONObject result = McpVmAutomation.packageJson(catalog.entry(imported.file), false);
            if (args.optBoolean("launch", false)) {
                JSONObject launched = McpVmAutomation.launch(imported.file.getName());
                result.put("launch", launched);
                if (args.optBoolean("wait_for_ui", false)) {
                    result.put("wait", waitForUi(new JSONObject()
                            .put("package", result.optString("package"))
                            .put("timeout_ms", args.optLong("timeout_ms", 60_000))));
                }
            }
            return result;
        } finally {
            if (!source.delete()) Log.w(TAG, "upload cleanup failed: " + source);
        }
    }

    private JSONObject launchApp(JSONObject args) throws Exception {
        String target = stringArg(args, "package", "name");
        if (target.isEmpty()) throw new IllegalArgumentException("package or name is required");
        JSONObject launched = McpVmAutomation.launch(target);
        if (args.optBoolean("wait_for_ui", false)) {
            launched.put("wait", waitForUi(new JSONObject()
                    .put("package", launched.optString("package"))
                    .put("timeout_ms", args.optLong("timeout_ms", 60_000))));
        }
        return launched;
    }

    private String stringArg(JSONObject args, String primary, String fallback) {
        String value = args.optString(primary, "");
        return value.isEmpty() ? args.optString(fallback, "") : value;
    }

    private int integerArg(JSONObject args, String name) {
        if (!args.has(name)) throw new IllegalArgumentException(name + " is required");
        Object value = args.opt(name);
        if (!(value instanceof Number)) throw new IllegalArgumentException(name + " must be an integer");
        return ((Number) value).intValue();
    }

    private static final class ToolResult {
        final JSONArray content;
        final boolean error;

        ToolResult(JSONArray content, boolean error) {
            this.content = content;
            this.error = error;
        }
    }

    private static ToolResult jsonTool(JSONObject value) throws Exception {
        return new ToolResult(new JSONArray().put(new JSONObject()
                .put("type", "text")
                .put("text", value.toString(2))), false);
    }

    private JSONArray packageList() {
        String activePackage = "";
        String activeApk = "";
        try {
            JSONObject session = McpVmAutomation.status().getJSONObject("session");
            activePackage = session.optString("package", "");
            activeApk = session.optString("apk", "");
        } catch (Throwable ignored) {
            // Package listing remains useful while the VM activity is restarting.
        }
        JSONArray packages = new JSONArray();
        for (ApkEntry entry : catalog.scan()) {
            boolean active = !activeApk.isEmpty()
                    ? activeApk.equals(entry.apk.getName())
                    : !activePackage.isEmpty() && activePackage.equals(entry.packageName);
            packages.put(McpVmAutomation.packageJson(entry, active));
        }
        return packages;
    }

    private JSONObject packageInfo(JSONObject args) throws Exception {
        String target = args.optString("package", args.optString("name", ""));
        if (target.isEmpty()) throw new IllegalArgumentException("package or name is required");
        ApkEntry entry = McpVmAutomation.findPackageOrName(catalog, target);
        if (entry == null) throw new IllegalArgumentException("package not found: " + target);
        boolean active = false;
        try {
            JSONObject session = McpVmAutomation.status().getJSONObject("session");
            active = entry.apk.getName().equals(session.optString("apk", ""));
        } catch (Throwable ignored) {
            // Package metadata remains available while the VM activity restarts.
        }
        return McpVmAutomation.packageJson(entry, active);
    }

    private JSONObject pullApk(JSONObject args) throws Exception {
        String target = args.optString("package", args.optString("name", ""));
        if (target.isEmpty()) throw new IllegalArgumentException("package or name is required");
        ApkEntry entry = McpVmAutomation.findPackageOrName(catalog, target);
        if (entry == null) throw new IllegalArgumentException("package not found: " + target);
        long maxBytes = Math.max(1, Math.min(128L * 1024 * 1024,
                args.optLong("max_bytes", 64L * 1024 * 1024)));
        if (entry.apk.length() > maxBytes) {
            throw new IllegalArgumentException("APK exceeds max_bytes: " + entry.apk.length());
        }
        byte[] bytes = java.nio.file.Files.readAllBytes(entry.apk.toPath());
        JSONObject value = McpVmAutomation.packageJson(entry, false);
        return value.put("size", bytes.length)
                .put("apk_base64", Base64.encodeToString(bytes, Base64.NO_WRAP));
    }

    private JSONObject removeApk(JSONObject args) throws Exception {
        String target = args.optString("package", args.optString("name", ""));
        if (target.isEmpty()) throw new IllegalArgumentException("package or name is required");
        ApkEntry entry = McpVmAutomation.findPackageOrName(catalog, target);
        if (entry == null) {
            String filename = safeName(target);
            File apk = new File(catalog.appsDir(), filename);
            if (!apk.isFile()) throw new IllegalArgumentException("package not found: " + target);
            entry = catalog.entry(apk);
        }
        boolean active = false;
        try {
            JSONObject session = McpVmAutomation.status().getJSONObject("session");
            active = entry.apk.getName().equals(session.optString("apk", ""));
            if (active && session.optBoolean("running", false)) {
                stopPackage(entry.apk.getName());
            }
        } catch (IllegalStateException unavailable) {
            try {
                if (NativeBridge.nativeSessionIsRunning()) throw unavailable;
            } catch (IllegalStateException rethrow) {
                throw rethrow;
            } catch (Throwable ignored) {
                // No live native session can survive without an attached activity.
            }
        }
        if (!entry.apk.delete()) {
            throw new IllegalStateException("failed to remove " + entry.apk.getName());
        }
        JSONObject value = McpVmAutomation.packageJson(entry, active);
        return value.put("removed", true).put("was_running", active);
    }

    private void waitForSessionStopped(long timeoutMs) throws Exception {
        long deadline = System.currentTimeMillis() + timeoutMs;
        while (System.currentTimeMillis() < deadline) {
            JSONObject session = McpVmAutomation.status().getJSONObject("session");
            if (!session.optBoolean("running", false)
                    && !session.optBoolean("native_session", false)) return;
            Thread.sleep(100);
        }
        throw new IllegalStateException("timed out waiting for VM app to stop");
    }

    private JSONObject stopPackage(String target) throws Exception {
        JSONObject value = McpVmAutomation.stop(target);
        if (value.optBoolean("was_running", false)) {
            waitForSessionStopped(15_000);
            value.put("stopped", true);
        } else {
            value.put("stopped", false);
        }
        return value;
    }

    private JSONObject statusReport() throws Exception {
        JSONObject value = new JSONObject()
                .put("running", running)
                .put("server_running", running)
                .put("bind_address", "0.0.0.0")
                .put("port", PORT)
                .put("mcp_path", PATH)
                .put("uploads", uploads.size());
        try {
            value.put("vm", McpVmAutomation.status());
        } catch (Throwable error) {
            value.put("vm_error", String.valueOf(error));
        }
        return value;
    }

    private JSONObject deviceInfo() throws Exception {
        JSONObject status = statusReport();
        JSONObject value = status.optJSONObject("vm");
        if (value != null) return value;
        String vmVersion;
        try {
            vmVersion = NativeBridge.nativeVmVersion();
        } catch (Throwable error) {
            vmVersion = "unavailable";
        }
        String abi = android.os.Build.SUPPORTED_ABIS.length > 0
                ? android.os.Build.SUPPORTED_ABIS[0] : "";
        return new JSONObject()
                .put("device", new JSONObject()
                        .put("manufacturer", android.os.Build.MANUFACTURER)
                        .put("model", android.os.Build.MODEL)
                        .put("release", android.os.Build.VERSION.RELEASE)
                        .put("sdk", android.os.Build.VERSION.SDK_INT)
                        .put("abi", abi)
                        .put("pid", android.os.Process.myPid())
                        .put("vm_version", vmVersion))
                .put("session", new JSONObject()
                        .put("running", false)
                        .put("session_mode", false)
                        .put("guest_available", false)
                        .put("native_session", false)
                        .put("apk", "")
                        .put("package", "")
                        .put("label", "")
                        .put("version_name", "")
                        .put("version_code", 0)
                        .put("width", 0)
                        .put("height", 0)
                        .put("progress", ""))
                .put("activity_available", false)
                .put("activity_error", status.optString("vm_error", ""));
    }

    private JSONObject getProps(JSONObject args) throws Exception {
        JSONObject vm = deviceInfo();
        JSONObject device = vm.getJSONObject("device");
        JSONObject session = vm.getJSONObject("session");
        JSONObject props = new JSONObject()
                .put("ro.product.manufacturer", device.optString("manufacturer"))
                .put("ro.product.model", device.optString("model"))
                .put("ro.build.version.release", device.optString("release"))
                .put("ro.build.version.sdk", String.valueOf(device.optInt("sdk")))
                .put("ro.product.cpu.abi", device.optString("abi"))
                .put("ro.serialno", "dexvm-local")
                .put("sys.boot_completed", session.optBoolean("running") ? "1" : "0")
                .put("vm.version", device.optString("vm_version"))
                .put("vm.package", session.optString("package"))
                .put("vm.apk", session.optString("apk"))
                .put("vm.display.width", String.valueOf(session.optInt("width")))
                .put("vm.display.height", String.valueOf(session.optInt("height")))
                .put("vm.progress", session.optString("progress"));
        String name = args.optString("name", "");
        if (!name.isEmpty()) {
            return new JSONObject().put("name", name)
                    .put("value", props.optString(name, ""));
        }
        return new JSONObject().put("properties", props);
    }

    private ToolResult screenshot(JSONObject args) throws Exception {
        double scale = args.optDouble("scale", 1.0);
        if (!Double.isFinite(scale) || scale < 0.1 || scale > 2.0) {
            throw new IllegalArgumentException("scale must be between 0.1 and 2.0");
        }
        JSONObject capture = McpVmAutomation.screenshot((float) scale);
        String png = capture.getString("png_base64");
        JSONObject metadata = new JSONObject(capture.toString());
        metadata.remove("png_base64");
        JSONArray content = new JSONArray()
                .put(new JSONObject().put("type", "image")
                        .put("data", png).put("mimeType", "image/png"))
                .put(new JSONObject().put("type", "text")
                        .put("text", metadata.toString(2)));
        return new ToolResult(content, false);
    }

    private JSONObject logcat(JSONObject args) throws Exception {
        JSONObject session = deviceInfo().getJSONObject("session");
        String progress = session.optString("progress", "");
        String filter = args.optString("filter", "");
        int limit = Math.max(1, Math.min(5_000, args.optInt("lines", 200)));
        String[] all = progress.split("\n", -1);
        List<String> selected = new ArrayList<>();
        for (String line : all) {
            if (filter.isEmpty() || line.toLowerCase(Locale.ROOT)
                    .contains(filter.toLowerCase(Locale.ROOT))) {
                selected.add(line);
            }
        }
        int start = Math.max(0, selected.size() - limit);
        List<String> tail = selected.subList(start, selected.size());
        String text = String.join("\n", tail);
        return new JSONObject()
                .put("source", "vm_progress")
                .put("line_count", tail.size())
                .put("lines", new JSONArray(tail))
                .put("text", text);
    }

    private JSONObject waitForUi(JSONObject args) throws Exception {
        String wanted = args.optString("package", "");
        boolean requireUi = args.optBoolean("require_ui", true);
        String text = args.optString("text", "");
        boolean contains = args.optBoolean("contains", true);
        long timeout = Math.max(100, Math.min(120_000, args.optLong("timeout_ms", 30_000)));
        long started = System.currentTimeMillis();
        JSONObject last = null;
        while (System.currentTimeMillis() - started < timeout) {
            JSONObject vm = deviceInfo();
            last = vm.optJSONObject("session");
            if (last != null) {
                String pkg = last.optString("package", "");
                boolean packageOk = wanted.isEmpty() || wanted.equals(pkg);
                boolean uiOk = !requireUi || last.optBoolean("guest_available", false);
                if (packageOk && uiOk && last.optBoolean("running", false)) {
                    JSONObject found = null;
                    if (!text.isEmpty()) {
                        try {
                            found = McpVmAutomation.findUi(new JSONObject()
                                    .put("text", text)
                                    .put("contains", contains));
                            if (found.optInt("match_count", 0) == 0) found = null;
                        } catch (IllegalStateException ignored) {
                            found = null;
                        }
                    }
                    if (text.isEmpty() || found != null) {
                        JSONObject result = new JSONObject()
                                .put("ready", true)
                                .put("waited_ms", System.currentTimeMillis() - started)
                                .put("session", last);
                        if (found != null) result.put("ui_match", found);
                        return result;
                    }
                }
            }
            Thread.sleep(100);
        }
        throw new IllegalStateException("timed out waiting for VM UI"
                + (last == null ? "" : ": " + last.toString()));
    }

    private JSONObject bugReport(JSONObject args) throws Exception {
        JSONObject report = new JSONObject()
                .put("status", statusReport())
                .put("properties", getProps(new JSONObject()));
        try {
            report.put("ui", McpVmAutomation.uiDump("json", false));
        } catch (Throwable error) {
            report.put("ui_error", String.valueOf(error));
        }
        report.put("log", logcat(new JSONObject()
                .put("lines", Math.max(1, Math.min(2_000, args.optInt("lines", 500))))));
        return report;
    }

    private JSONArray toolDefinitions() throws Exception {
        JSONArray tools = new JSONArray();
        tools.put(tool("device_status",
                "Return VM device, display and active app/session status.",
                new JSONObject(), new JSONArray()));
        tools.put(tool("list_apps",
                "List installed VM apps with package, version, UID, path and active state.",
                new JSONObject(), new JSONArray()));
        tools.put(tool("app_info",
                "Return metadata for one installed VM app.",
                new JSONObject()
                        .put("package", stringProperty("Package name"))
                        .put("name", stringProperty("APK filename or label")),
                new JSONArray()));
        tools.put(tool("install_app",
                "Install an uploaded or base64 APK into the VM catalog.",
                new JSONObject()
                        .put("upload_id", stringProperty("ID returned by POST /upload"))
                        .put("apk_base64", stringProperty("Base64 APK bytes"))
                        .put("filename", stringProperty("APK filename"))
                        .put("replace", booleanProperty("Replace the same package name"))
                        .put("launch", booleanProperty("Launch after install"))
                        .put("wait_for_ui", booleanProperty("Wait for first rendered UI after launch"))
                        .put("timeout_ms", integerProperty("Launch/UI wait timeout", 100, 120_000)),
                new JSONArray()));
        tools.put(tool("launch_app",
                "Launch an installed VM app by package, APK filename or label.",
                new JSONObject()
                        .put("package", stringProperty("Package name"))
                        .put("name", stringProperty("APK filename or label"))
                        .put("wait_for_ui", booleanProperty("Wait for first rendered UI"))
                        .put("timeout_ms", integerProperty("UI wait timeout", 100, 120_000)),
                new JSONArray()));
        tools.put(tool("stop_app",
                "Stop the currently running VM app.",
                new JSONObject()
                        .put("package", stringProperty("Expected package name"))
                        .put("name", stringProperty("Expected APK filename")),
                new JSONArray()));
        tools.put(tool("uninstall_app",
                "Stop if needed and remove an installed VM app.",
                new JSONObject()
                        .put("package", stringProperty("Package name"))
                        .put("name", stringProperty("APK filename")),
                new JSONArray()));
        tools.put(tool("pull_app",
                "Return an installed APK as base64.",
                new JSONObject()
                        .put("package", stringProperty("Package name"))
                        .put("name", stringProperty("APK filename"))
                        .put("max_bytes", integerProperty("Maximum APK size", 1, 134_217_728)),
                new JSONArray()));
        tools.put(tool("input_tap",
                "Tap guest display coordinates.",
                new JSONObject()
                        .put("x", integerProperty("X in guest pixels", 0, 20_000))
                        .put("y", integerProperty("Y in guest pixels", 0, 20_000))
                        .put("duration_ms", integerProperty("Tap duration", 1, 60_000)),
                new JSONArray().put("x").put("y")));
        tools.put(tool("input_swipe",
                "Swipe between guest display coordinates.",
                new JSONObject()
                        .put("x1", integerProperty("Start X", 0, 20_000))
                        .put("y1", integerProperty("Start Y", 0, 20_000))
                        .put("x2", integerProperty("End X", 0, 20_000))
                        .put("y2", integerProperty("End Y", 0, 20_000))
                        .put("duration_ms", integerProperty("Swipe duration", 1, 60_000)),
                new JSONArray().put("x1").put("y1").put("x2").put("y2")));
        tools.put(tool("input_text",
                "Append text to the focused guest input field or a selected object id.",
                new JSONObject()
                        .put("text", stringProperty("UTF-8 text; %s is accepted as a space"))
                        .put("object_id", integerProperty("Optional guest object id", 0,
                                Integer.MAX_VALUE))
                        .put("clear", booleanProperty("Replace existing field text")),
                new JSONArray().put("text")));
        tools.put(tool("input_key",
                "Dispatch a key event to the focused guest view.",
                new JSONObject().put("keycode", stringProperty(
                        "Numeric or symbolic keycode, for example 4 or KEYCODE_BACK")),
                new JSONArray().put("keycode")));
        tools.put(tool("dump_ui",
                "Dump the live guest UI tree with object ids, state and guest-pixel bounds.",
                new JSONObject()
                        .put("format", new JSONObject().put("type", "string")
                                .put("enum", new JSONArray().put("json").put("xml")))
                        .put("include_invisible", booleanProperty("Include invisible nodes")),
                new JSONArray()));
        tools.put(tool("find_ui",
                "Find visible UI nodes by text, content description or object id.",
                new JSONObject()
                        .put("object_id", integerProperty("Guest object id", 0, Integer.MAX_VALUE))
                        .put("text", stringProperty("Visible text"))
                        .put("content_description", stringProperty("Content description"))
                        .put("contains", booleanProperty("Use substring matching"))
                        .put("limit", integerProperty("Maximum matches", 1, 1_000)),
                new JSONArray()));
        tools.put(tool("tap_ui",
                "Tap a UI node by object id, text or content description.",
                new JSONObject()
                        .put("object_id", integerProperty("Guest object id", 0, Integer.MAX_VALUE))
                        .put("text", stringProperty("Visible text"))
                        .put("content_description", stringProperty("Content description"))
                        .put("contains", booleanProperty("Use substring matching"))
                        .put("index", integerProperty("Match index", 0, Integer.MAX_VALUE)),
                new JSONArray()));
        tools.put(tool("screenshot",
                "Capture the guest display as a PNG MCP image.",
                new JSONObject().put("scale", new JSONObject().put("type", "number")
                        .put("minimum", 0.1).put("maximum", 2.0)),
                new JSONArray()));
        tools.put(tool("read_logs",
                "Read the VM run progress log.",
                new JSONObject()
                        .put("lines", integerProperty("Trailing line count", 1, 5_000))
                        .put("filter", stringProperty("Case-insensitive substring filter")),
                new JSONArray()));
        tools.put(tool("get_properties",
                "Read VM device, display, package and runtime properties.",
                new JSONObject().put("name", stringProperty("Optional property name")),
                new JSONArray()));
        tools.put(tool("wait_for_ui",
                "Wait for a VM app to run, render UI, and optionally contain text.",
                new JSONObject()
                        .put("package", stringProperty("Expected package name"))
                        .put("text", stringProperty("Text to wait for"))
                        .put("contains", booleanProperty("Use substring matching for text"))
                        .put("require_ui", booleanProperty("Require rendered UI"))
                        .put("timeout_ms", integerProperty("Timeout", 100, 120_000)),
                new JSONArray()));
        tools.put(tool("bug_report",
                "Collect VM status, properties, UI hierarchy and logs.",
                new JSONObject().put("lines", integerProperty(
                        "Trailing log lines", 1, 2_000)),
                new JSONArray()));
        return tools;
    }

    private JSONObject tool(String name, String description, JSONObject properties,
                            JSONArray required) throws Exception {
        return new JSONObject()
                .put("name", name)
                .put("description", description)
                .put("inputSchema", new JSONObject()
                        .put("type", "object")
                        .put("properties", properties)
                        .put("required", required)
                        .put("additionalProperties", false));
    }

    private JSONObject stringProperty(String description) throws Exception {
        return new JSONObject().put("type", "string").put("description", description);
    }

    private JSONObject booleanProperty(String description) throws Exception {
        return new JSONObject().put("type", "boolean").put("description", description);
    }

    private JSONObject integerProperty(String description, int minimum, int maximum)
            throws Exception {
        return new JSONObject().put("type", "integer")
                .put("description", description)
                .put("minimum", minimum)
                .put("maximum", maximum);
    }

    private JSONObject result(Object id, JSONObject result) throws Exception {
        return new JSONObject().put("jsonrpc", "2.0").put("id", id).put("result", result);
    }

    private JSONObject rpcError(Object id, int code, String message) throws Exception {
        return new JSONObject().put("jsonrpc", "2.0").put("id", id)
                .put("error", new JSONObject().put("code", code).put("message", message));
    }

    private void writeJson(OutputStream out, int status, JSONObject body, boolean sse)
            throws Exception {
        byte[] payload;
        String contentType;
        if (sse) {
            payload = ("event: message\ndata: " + body.toString() + "\n\n")
                    .getBytes(StandardCharsets.UTF_8);
            contentType = "text/event-stream";
        } else {
            payload = body.toString().getBytes(StandardCharsets.UTF_8);
            contentType = "application/json";
        }
        String header = "HTTP/1.1 " + status + " " + reason(status) + "\r\n"
                + "Content-Type: " + contentType + "; charset=utf-8\r\n"
                + "Content-Length: " + payload.length + "\r\n"
                + "Mcp-Session-Id: " + sessionId + "\r\n"
                + "Access-Control-Allow-Origin: *\r\n"
                + "Connection: close\r\n\r\n";
        out.write(header.getBytes(StandardCharsets.US_ASCII));
        out.write(payload);
        out.flush();
    }

    private void writeEmpty(OutputStream out, int status) throws IOException {
        String header = "HTTP/1.1 " + status + " " + reason(status) + "\r\n"
                + "Mcp-Session-Id: " + sessionId + "\r\n"
                + "Access-Control-Allow-Origin: *\r\n"
                + "Content-Length: 0\r\n"
                + "Connection: close\r\n\r\n";
        out.write(header.getBytes(StandardCharsets.US_ASCII));
        out.flush();
    }

    private static String reason(int status) {
        if (status == 200) return "OK";
        if (status == 202) return "Accepted";
        if (status == 204) return "No Content";
        if (status == 400) return "Bad Request";
        if (status == 404) return "Not Found";
        if (status == 413) return "Payload Too Large";
        return "Error";
    }

    private static Map<String, String> readHeaders(InputStream in) throws IOException {
        Map<String, String> headers = new LinkedHashMap<>();
        while (true) {
            String line = readLine(in);
            if (line == null || line.isEmpty()) break;
            int colon = line.indexOf(':');
            if (colon > 0) {
                headers.put(line.substring(0, colon).trim().toLowerCase(Locale.ROOT),
                        line.substring(colon + 1).trim());
            }
        }
        return headers;
    }

    private static String readLine(InputStream in) throws IOException {
        ByteArrayOutputStream line = new ByteArrayOutputStream();
        int value;
        while ((value = in.read()) != -1) {
            if (value == '\n') break;
            if (value != '\r') line.write(value);
            if (line.size() > 16 * 1024) throw new IOException("header line too long");
        }
        if (value == -1 && line.size() == 0) return null;
        return line.toString("UTF-8");
    }

    private static byte[] readBody(InputStream in, int length) throws IOException {
        ByteArrayOutputStream body = new ByteArrayOutputStream(length);
        copy(in, body, length);
        return body.toByteArray();
    }

    private static void copy(InputStream in, OutputStream out, int length) throws IOException {
        byte[] buffer = new byte[64 * 1024];
        int remaining = length;
        while (remaining > 0) {
            int count = in.read(buffer, 0, Math.min(buffer.length, remaining));
            if (count < 0) throw new IOException("unexpected end of request");
            out.write(buffer, 0, count);
            remaining -= count;
        }
    }

    private static int parseLength(String value) {
        if (value == null) return 0;
        try {
            return Integer.parseInt(value);
        } catch (Throwable ignored) {
            return -1;
        }
    }

    private static boolean acceptsSse(String accept) {
        if (accept == null) return false;
        return accept.contains("text/event-stream") && !accept.contains("application/json");
    }

    private static String queryParameter(String target, String name) {
        int query = target.indexOf('?');
        if (query < 0) return null;
        for (String item : target.substring(query + 1).split("&")) {
            int equals = item.indexOf('=');
            String key = equals >= 0 ? item.substring(0, equals) : item;
            if (!name.equals(decodeQueryComponent(key))) continue;
            String value = equals >= 0 ? item.substring(equals + 1) : "";
            return decodeQueryComponent(value);
        }
        return null;
    }

    private static String decodeQueryComponent(String value) {
        try {
            return URLDecoder.decode(value, StandardCharsets.UTF_8.name());
        } catch (java.io.UnsupportedEncodingException impossible) {
            return value;
        }
    }

    private File uploadDir() {
        File dir = new File(context.getFilesDir(), "mcp-uploads");
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }

    private static String safeName(String name) {
        String base = new File(name).getName().replaceAll("[^A-Za-z0-9._-]", "_");
        if (base.isEmpty()) base = "uploaded.apk";
        if (!base.toLowerCase(Locale.ROOT).endsWith(".apk")) base += ".apk";
        return base;
    }

    private static final class UploadedApk {
        final File file;
        final String filename;

        UploadedApk(File file, String filename) {
            this.file = file;
            this.filename = filename;
        }
    }
}
