package com.dexvm.host;

import android.content.Context;
import android.content.Intent;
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
import java.util.LinkedHashMap;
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
                    InetAddress.getByName("127.0.0.1"), PORT));
            socket = serverSocket;
            running = true;
            Thread accept = new Thread(this::acceptLoop, "dexvm-mcp-http");
            accept.start();
            Log.i(TAG, "MCP HTTP listening on 127.0.0.1:" + PORT + PATH);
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
                                .put("version", "1.0.0"))
                        .put("instructions",
                                "Use install_apk with upload_id or apk_base64."));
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
                JSONObject value = callTool(tool, args);
                return result(id, new JSONObject()
                        .put("content", new JSONArray().put(new JSONObject()
                                .put("type", "text")
                                .put("text", value.toString(2))))
                        .put("isError", false));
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

    private JSONObject callTool(String name, JSONObject args) throws Exception {
        if ("install_apk".equals(name)) {
            File source;
            String filename;
            String uploadId = args.optString("upload_id", "");
            if (!uploadId.isEmpty()) {
                UploadedApk upload = uploads.remove(uploadId);
                if (upload == null) throw new IllegalArgumentException("unknown upload_id");
                source = upload.file;
                filename = upload.filename;
            } else {
                String base64 = args.optString("apk_base64", "");
                if (base64.isEmpty()) {
                    throw new IllegalArgumentException("upload_id or apk_base64 is required");
                }
                filename = safeName(args.optString("filename", "uploaded.apk"));
                source = new File(uploadDir(), UUID.randomUUID() + ".apk");
                try (FileOutputStream out = new FileOutputStream(source)) {
                    out.write(Base64.decode(base64, Base64.DEFAULT));
                }
            }
            try {
                ApkCatalog.ImportResult imported =
                        catalog.importFromFile(source, filename);
                if (imported.file == null) throw new IllegalStateException(imported.message);
                boolean launch = args.optBoolean("launch", false);
                JSONObject result = new JSONObject()
                        .put("apk", imported.file.getName())
                        .put("path", imported.file.getAbsolutePath())
                        .put("launched", launch);
                if (launch) launchApk(imported.file.getName());
                return result;
            } finally {
                if (!source.delete()) Log.w(TAG, "upload cleanup failed: " + source);
            }
        }
        if ("list_apks".equals(name)) {
            JSONArray apps = new JSONArray();
            for (ApkEntry entry : catalog.scan()) {
                apps.put(new JSONObject()
                        .put("name", entry.apk.getName())
                        .put("label", entry.label)
                        .put("path", entry.apk.getAbsolutePath()));
            }
            return new JSONObject().put("apps", apps);
        }
        if ("launch_apk".equals(name)) {
            String filename = safeName(args.optString("name", ""));
            File apk = new File(catalog.appsDir(), filename);
            if (!apk.isFile()) throw new IllegalArgumentException("APK not found: " + filename);
            launchApk(filename);
            return new JSONObject().put("apk", filename).put("launched", true);
        }
        if ("remove_apk".equals(name)) {
            String filename = safeName(args.optString("name", ""));
            File apk = new File(catalog.appsDir(), filename);
            if (!apk.isFile()) throw new IllegalArgumentException("APK not found: " + filename);
            if (!apk.delete()) throw new IllegalStateException("failed to remove " + filename);
            return new JSONObject().put("apk", filename).put("removed", true);
        }
        if ("status".equals(name)) {
            return new JSONObject()
                    .put("running", running)
                    .put("port", PORT)
                    .put("mcp_path", PATH)
                    .put("uploads", uploads.size());
        }
        throw new IllegalArgumentException("unknown tool: " + name);
    }

    private void launchApk(String filename) {
        Intent intent = new Intent(context, MainActivity.class);
        intent.setAction(MainActivity.ACTION_MCP_LAUNCH);
        intent.putExtra(MainActivity.EXTRA_MCP_APK_NAME, filename);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        context.startActivity(intent);
    }

    private JSONArray toolDefinitions() throws Exception {
        JSONArray tools = new JSONArray();
        tools.put(tool("install_apk",
                "Install an uploaded or base64 APK into the VM app catalog.",
                new JSONObject()
                        .put("upload_id", stringProperty("ID returned by POST /upload"))
                        .put("apk_base64", stringProperty("APK bytes encoded as base64"))
                        .put("filename", stringProperty("Optional APK filename"))
                        .put("launch", booleanProperty("Launch after import")),
                new JSONArray()));
        tools.put(tool("list_apks", "List imported APKs.", new JSONObject(), new JSONArray()));
        tools.put(tool("launch_apk", "Launch an imported APK.",
                new JSONObject().put("name", stringProperty("Catalog APK filename")),
                new JSONArray().put("name")));
        tools.put(tool("remove_apk", "Remove an imported APK.",
                new JSONObject().put("name", stringProperty("Catalog APK filename")),
                new JSONArray().put("name")));
        tools.put(tool("status", "Return MCP server status.", new JSONObject(), new JSONArray()));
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
