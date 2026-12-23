package com.nestvm.host.mcp;

import android.annotation.SuppressLint;
import android.content.Context;
import android.util.Base64;
import android.util.Log;

import com.nestvm.host.HostApplication;
import com.nestvm.host.NativeBridge;
import com.nestvm.host.catalog.ApkCatalog;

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
    private static final String TAG = "NestVmMcp";
    private static final long MAX_UPLOAD_BYTES = 512L * 1024 * 1024;
    private static final int MAX_JSON_BYTES = 16 * 1024 * 1024;
    private static final int MAX_PENDING_UPLOADS = 32;
    private static final long UPLOAD_TTL_MS = 60L * 60 * 1000;
    @SuppressLint("StaticFieldLeak") // The context below is application-scoped.
    private static McpHttpServer instance;

    private final Context context;
    private final ApkCatalog catalog;
    private final McpAppService appService;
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
        this.catalog = HostApplication.catalog(context);
        this.appService = new McpAppService(context, catalog, this::waitForUi);
    }

    private boolean startInternal() {
        try {
            clearUploadDirectory();
            ServerSocket serverSocket = new ServerSocket();
            serverSocket.setReuseAddress(true);
            serverSocket.bind(new InetSocketAddress(
                    InetAddress.getByName("0.0.0.0"), PORT));
            socket = serverSocket;
            running = true;
            Thread accept = new Thread(this::acceptLoop, "nestvm-mcp-http");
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
        for (UploadedApk upload : uploads.values()) {
            if (!upload.file.delete()) Log.w(TAG, "upload cleanup failed: " + upload.file);
        }
        uploads.clear();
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
            if (length < 0) {
                writeJson(rawOut, 400,
                        new JSONObject().put("error", "invalid content-length"), false);
                return;
            }
            if (length > MAX_UPLOAD_BYTES) {
                writeJson(rawOut, 413, new JSONObject().put("error", "payload too large"), false);
                return;
            }
            if ("100-continue".equalsIgnoreCase(headers.get("expect")) && length > 0) {
                rawOut.write("HTTP/1.1 100 Continue\r\n\r\n"
                        .getBytes(StandardCharsets.US_ASCII));
                rawOut.flush();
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
                if (length > MAX_JSON_BYTES) {
                    writeJson(rawOut, 413,
                            new JSONObject().put("error", "JSON payload too large"), false);
                    return;
                }
                byte[] body = readBody(rawIn, length);
                JSONObject request;
                try {
                    request = new JSONObject(new String(body, StandardCharsets.UTF_8));
                } catch (org.json.JSONException parseError) {
                    writeJson(rawOut, 400,
                            rpcError(JSONObject.NULL, -32700, "parse error"), false);
                    return;
                }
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
        filename = McpAppService.safeName(filename);
        pruneUploads();
        String id = UUID.randomUUID().toString().replace("-", "");
        File dir = uploadDir();
        File file = new File(dir, id + ".apk");
        boolean accepted = false;
        try {
            try (FileOutputStream stream = new FileOutputStream(file)) {
                copy(in, stream, length);
            }
            uploads.put(id, new UploadedApk(file, filename, System.currentTimeMillis()));
            accepted = true;
        } finally {
            if (!accepted && !file.delete() && file.exists()) {
                Log.w(TAG, "failed upload cleanup failed: " + file);
            }
        }
        JSONObject result = new JSONObject()
                .put("upload_id", id)
                .put("filename", filename)
                .put("size", file.length());
        writeJson(out, 200, result, false);
    }

    private JSONObject handleJsonRpc(JSONObject request) throws Exception {
        Object id = request.opt("id");
        boolean notification = !request.has("id");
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
                return result(id, new JSONObject().put(
                        "tools", McpToolCatalog.definitions()));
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
            if (notification || method.startsWith("notifications/")) return null;
            return rpcError(id, -32601, "method not found: " + method);
        } catch (Throwable error) {
            Log.w(TAG, "MCP tool failed: " + method, error);
            if (notification) return null;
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
            JSONArray apps = appService.list();
            return jsonTool(new JSONObject().put("apps", apps).put("count", apps.length()));
        }
        if ("app_info".equals(name)) return jsonTool(appService.info(args));
        if ("install_app".equals(name)) return jsonTool(installApp(args));
        if ("uninstall_app".equals(name)) return jsonTool(appService.remove(args));
        if ("pull_app".equals(name)) return jsonTool(appService.pull(args));
        if ("launch_app".equals(name)) return jsonTool(appService.launch(args));
        if ("stop_app".equals(name)) {
            return jsonTool(appService.stop(McpArgs.stringArg(args, "package", "name")));
        }
        if ("input_tap".equals(name)) {
            JSONObject input = new JSONObject()
                    .put("action", "tap")
                    .put("x", McpArgs.integerArg(args, "x"))
                    .put("y", McpArgs.integerArg(args, "y"))
                    .put("duration_ms", args.optLong("duration_ms", 50));
            return jsonTool(McpVmGateway.input(input));
        }
        if ("input_swipe".equals(name)) {
            JSONObject input = new JSONObject()
                    .put("action", "swipe")
                    .put("x1", McpArgs.integerArg(args, "x1"))
                    .put("y1", McpArgs.integerArg(args, "y1"))
                    .put("x2", McpArgs.integerArg(args, "x2"))
                    .put("y2", McpArgs.integerArg(args, "y2"))
                    .put("duration_ms", args.optInt("duration_ms", 300));
            return jsonTool(McpVmGateway.input(input));
        }
        if ("input_text".equals(name)) {
            JSONObject input = new JSONObject()
                    .put("action", "text")
                    .put("text", args.optString("text", ""))
                    .put("object_id", args.optInt("object_id", 0))
                    .put("clear", args.optBoolean("clear", false));
            return jsonTool(McpVmGateway.input(input));
        }
        if ("input_key".equals(name)) {
            JSONObject input = new JSONObject()
                    .put("action", "keyevent")
                    .put("keycode", args.optString("keycode", ""));
            return jsonTool(McpVmGateway.input(input));
        }
        if ("input_gamepad".equals(name)) {
            JSONObject input = new JSONObject().put("action", "gamepad");
            for (String key : new String[] {
                    "axis_x", "axis_y", "axis_z", "axis_rz", "hat_x", "hat_y"
            }) {
                input.put(key, args.optDouble(key, 0.0));
            }
            return jsonTool(McpVmGateway.input(input));
        }
        if ("dump_ui".equals(name)) {
            return jsonTool(McpVmGateway.uiDump(
                    args.optString("format", "json"),
                    args.optBoolean("include_invisible", false)));
        }
        if ("find_ui".equals(name)) return jsonTool(McpVmGateway.findUi(args));
        if ("tap_ui".equals(name)) return jsonTool(McpVmGateway.tapUi(args));
        if ("accessibility_action".equals(name)) {
            return jsonTool(McpVmGateway.accessibilityAction(args));
        }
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
            filename = McpAppService.safeName(args.optString("filename", "uploaded.apk"));
            source = new File(uploadDir(), UUID.randomUUID() + ".apk");
            try (FileOutputStream out = new FileOutputStream(source)) {
                out.write(Base64.decode(base64, Base64.DEFAULT));
            }
        } else {
            throw new IllegalArgumentException("upload_id or apk_base64 is required");
        }
        try {
            return appService.install(source, filename, args);
        } finally {
            if (!source.delete()) Log.w(TAG, "upload cleanup failed: " + source);
        }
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

    private JSONObject statusReport() throws Exception {
        JSONObject value = new JSONObject()
                .put("running", running)
                .put("server_running", running)
                .put("bind_address", "0.0.0.0")
                .put("port", PORT)
                .put("mcp_path", PATH)
                .put("uploads", uploads.size());
        try {
            value.put("vm", McpVmGateway.status());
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
                .put("ro.serialno", "nestvm-local")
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
        JSONObject capture = McpVmGateway.screenshot((float) scale);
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
                            found = McpVmGateway.findUi(new JSONObject()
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
            report.put("ui", McpVmGateway.uiDump("json", false));
        } catch (Throwable error) {
            report.put("ui_error", String.valueOf(error));
        }
        report.put("log", logcat(new JSONObject()
                .put("lines", Math.max(1, Math.min(2_000, args.optInt("lines", 500))))));
        return report;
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
                + "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
                + "Access-Control-Allow-Headers: Content-Type, Accept, Mcp-Session-Id\r\n"
                + "Access-Control-Expose-Headers: Mcp-Session-Id\r\n"
                + "Connection: close\r\n\r\n";
        out.write(header.getBytes(StandardCharsets.US_ASCII));
        out.write(payload);
        out.flush();
    }

    private void writeEmpty(OutputStream out, int status) throws IOException {
        String header = "HTTP/1.1 " + status + " " + reason(status) + "\r\n"
                + "Mcp-Session-Id: " + sessionId + "\r\n"
                + "Access-Control-Allow-Origin: *\r\n"
                + "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
                + "Access-Control-Allow-Headers: Content-Type, Accept, Mcp-Session-Id\r\n"
                + "Access-Control-Expose-Headers: Mcp-Session-Id\r\n"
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
        int count = 0;
        int totalBytes = 0;
        while (true) {
            String line = readLine(in);
            if (line == null || line.isEmpty()) break;
            if (++count > 128 || (totalBytes += line.length()) > 64 * 1024) {
                throw new IOException("request headers too large");
            }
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
        String value = accept.toLowerCase(Locale.ROOT);
        return value.contains("text/event-stream") && !value.contains("application/json");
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

    private void pruneUploads() {
        long cutoff = System.currentTimeMillis() - UPLOAD_TTL_MS;
        for (Map.Entry<String, UploadedApk> entry : uploads.entrySet()) {
            if (entry.getValue().createdAt < cutoff) {
                UploadedApk removed = uploads.remove(entry.getKey());
                if (removed != null && !removed.file.delete()) {
                    Log.w(TAG, "upload cleanup failed: " + removed.file);
                }
            }
        }
        while (uploads.size() >= MAX_PENDING_UPLOADS) {
            Map.Entry<String, UploadedApk> oldest = null;
            for (Map.Entry<String, UploadedApk> entry : uploads.entrySet()) {
                if (oldest == null || entry.getValue().createdAt < oldest.getValue().createdAt) {
                    oldest = entry;
                }
            }
            if (oldest == null) break;
            UploadedApk removed = uploads.remove(oldest.getKey());
            if (removed != null && !removed.file.delete()) {
                Log.w(TAG, "upload cleanup failed: " + removed.file);
            }
        }
    }

    private void clearUploadDirectory() {
        File[] files = uploadDir().listFiles((dir, name) -> name.endsWith(".apk"));
        if (files == null) return;
        for (File file : files) {
            if (!file.delete()) Log.w(TAG, "orphan upload cleanup failed: " + file);
        }
    }

    private static final class UploadedApk {
        final File file;
        final String filename;
        final long createdAt;

        UploadedApk(File file, String filename, long createdAt) {
            this.file = file;
            this.filename = filename;
            this.createdAt = createdAt;
        }
    }
}
