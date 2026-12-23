package com.nestvm.host.mcp;

import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;

import com.nestvm.host.catalog.ApkCatalog;

import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;

/**
 * Local MCP import client used by the Android UI.
 *
 * The UI is not allowed to copy an APK directly into the catalog: selecting a
 * document produces a temporary upload, which is sent to the device-local MCP
 * HTTP endpoint and installed through the {@code install_app} tool.
 */
public final class McpImportClient {
    private static final String BASE_URL = "http://127.0.0.1:" + McpHttpServer.PORT;

    private McpImportClient() {
    }

    public static ApkCatalog.ImportResult importUri(Context context, Uri uri) {
        File temporary = null;
        try {
            String displayName = displayName(context, uri);
            temporary = File.createTempFile("mcp-import-", ".apk", context.getCacheDir());
            try (InputStream in = context.getContentResolver().openInputStream(uri);
                 OutputStream out = new FileOutputStream(temporary)) {
                if (in == null) throw new IllegalStateException("无法读取所选 APK");
                copy(in, out);
            }
            return installThroughMcp(context, temporary, displayName);
        } catch (Throwable error) {
            return new ApkCatalog.ImportResult(null, "MCP 导入失败: " + error);
        } finally {
            if (temporary != null) temporary.delete();
        }
    }

    private static ApkCatalog.ImportResult installThroughMcp(
            Context context, File apk, String displayName)
            throws Exception {
        McpHttpServer.start(context); // Keep the single device-local import service warm.
        waitForHealth();

        String encodedName = URLEncoder.encode(displayName, StandardCharsets.UTF_8.name())
                .replace("+", "%20");
        HttpURLConnection upload = (HttpURLConnection) new URL(
                BASE_URL + "/upload?filename=" + encodedName).openConnection();
        try {
            upload.setRequestMethod("POST");
            upload.setDoOutput(true);
            upload.setFixedLengthStreamingMode(apk.length());
            upload.setRequestProperty("Content-Type", "application/octet-stream");
            try (InputStream in = new FileInputStream(apk);
                 OutputStream out = upload.getOutputStream()) {
                copy(in, out);
            }
            JSONObject uploaded = new JSONObject(readResponse(upload));
            String uploadId = uploaded.optString("upload_id", "");
            if (uploadId.isEmpty()) throw new IllegalStateException("MCP 上传未返回 upload_id");

            JSONObject initialize = new JSONObject()
                    .put("jsonrpc", "2.0")
                    .put("id", 1)
                    .put("method", "initialize")
                    .put("params", new JSONObject()
                            .put("protocolVersion", "2024-11-05")
                            .put("capabilities", new JSONObject())
                            .put("clientInfo", new JSONObject()
                                    .put("name", "android-vm-ui")
                                    .put("version", "1")));
            postMcp(initialize);

            JSONObject install = new JSONObject()
                    .put("jsonrpc", "2.0")
                    .put("id", 2)
                    .put("method", "tools/call")
                    .put("params", new JSONObject()
                            .put("name", "install_app")
                            .put("arguments", new JSONObject()
                                    .put("upload_id", uploadId)
                                    .put("replace", true)));
            JSONObject result = postMcp(install).getJSONObject("result");
            if (result.optBoolean("isError", false)) {
                throw new IllegalStateException(toolText(result));
            }
            JSONObject installed = new JSONObject(toolText(result));
            File file = new File(installed.getString("path"));
            if (!file.isFile()) throw new IllegalStateException("MCP 安装文件不存在");
            return new ApkCatalog.ImportResult(file, "已通过 MCP 导入 " + file.getName());
        } finally {
            upload.disconnect();
        }
    }

    private static void waitForHealth() throws Exception {
        Throwable last = null;
        for (int i = 0; i < 50; i++) {
            try {
                HttpURLConnection health = (HttpURLConnection)
                        new URL(BASE_URL + "/health").openConnection();
                try {
                    health.setConnectTimeout(500);
                    health.setReadTimeout(500);
                    if (health.getResponseCode() == 200) {
                        JSONObject body = new JSONObject(readResponse(health));
                        if (body.optBoolean("ok", false)) return;
                    }
                } finally {
                    health.disconnect();
                }
            } catch (Throwable error) {
                last = error;
            }
            Thread.sleep(100);
        }
        throw new IllegalStateException("MCP HTTP 服务未就绪", last);
    }

    private static JSONObject postMcp(JSONObject request) throws Exception {
        HttpURLConnection connection = (HttpURLConnection) new URL(
                BASE_URL + McpHttpServer.PATH).openConnection();
        try {
            connection.setRequestMethod("POST");
            connection.setDoOutput(true);
            connection.setRequestProperty("Content-Type", "application/json");
            byte[] payload = request.toString().getBytes(StandardCharsets.UTF_8);
            connection.setFixedLengthStreamingMode(payload.length);
            try (OutputStream out = connection.getOutputStream()) {
                out.write(payload);
            }
            return new JSONObject(readResponse(connection));
        } finally {
            connection.disconnect();
        }
    }

    private static String toolText(JSONObject result) throws Exception {
        return result.getJSONArray("content").getJSONObject(0).getString("text");
    }

    private static String readResponse(HttpURLConnection connection) throws Exception {
        int status = connection.getResponseCode();
        InputStream in = status >= 200 && status < 300
                ? connection.getInputStream() : connection.getErrorStream();
        String text = in == null ? "" : readAll(in);
        if (status < 200 || status >= 300) {
            throw new IllegalStateException("MCP HTTP " + status + ": " + text);
        }
        return text;
    }

    private static String readAll(InputStream in) throws Exception {
        java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
        try (InputStream input = in) {
            copy(input, out);
        }
        return out.toString("UTF-8");
    }

    private static String displayName(Context context, Uri uri) {
        try (Cursor cursor = context.getContentResolver().query(uri, null, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                int index = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (index >= 0) {
                    String name = cursor.getString(index);
                    if (name != null && !name.isEmpty()) return name;
                }
            }
        } catch (Throwable ignored) {
        }
        return "imported.apk";
    }

    private static void copy(InputStream in, OutputStream out) throws Exception {
        byte[] buffer = new byte[64 * 1024];
        int count;
        while ((count = in.read(buffer)) > 0) out.write(buffer, 0, count);
    }
}
