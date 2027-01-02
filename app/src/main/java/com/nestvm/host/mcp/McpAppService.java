package com.nestvm.host.mcp;

import android.content.Context;
import android.util.Base64;

import com.nestvm.host.catalog.ApkCatalog;
import com.nestvm.host.catalog.ApkEntry;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.util.Locale;

/** APK catalog and VM session operations exposed by MCP app tools. */
final class McpAppService {
    @FunctionalInterface
    interface UiWaiter {
        JSONObject waitForUi(JSONObject args) throws Exception;
    }

    private final Context context;
    private final ApkCatalog catalog;
    private final UiWaiter uiWaiter;

    McpAppService(Context context, ApkCatalog catalog, UiWaiter uiWaiter) {
        this.context = context;
        this.catalog = catalog;
        this.uiWaiter = uiWaiter;
    }

    JSONObject install(File source, String filename, JSONObject args) throws Exception {
        ApkEntry previous = findReplacementTarget(source, args.optBoolean("replace", false));
        if (previous != null) stopPreviousPackage(previous);
        ApkCatalog.ImportResult imported = previous == null
                ? catalog.importFromFile(source, filename)
                : catalog.replaceFromFile(source, previous.apk);
        if (imported.file == null) throw new IllegalStateException(imported.message);

        JSONObject result = McpVmGateway.packageJson(catalog.entry(imported.file), false);
        if (args.optBoolean("launch", false)) {
            JSONObject launched = McpVmGateway.launch(imported.file.getName());
            result.put("launch", launched);
            if (args.optBoolean("wait_for_ui", false)) {
                result.put("wait", uiWaiter.waitForUi(new JSONObject()
                        .put("package", result.optString("package"))
                        .put("timeout_ms", args.optLong("timeout_ms", 60_000))));
            }
        }
        return result;
    }

    JSONObject launch(JSONObject args) throws Exception {
        String target = McpArgs.stringArg(args, "package", "name");
        if (target.isEmpty()) throw new IllegalArgumentException("package or name is required");
        String activityClass = McpArgs.stringArg(args, "activity", "");
        JSONObject launched = activityClass.isEmpty()
                ? McpVmGateway.launch(target)
                : McpVmGateway.launchActivity(target, activityClass);
        if (args.optBoolean("wait_for_ui", false)) {
            launched.put("wait", uiWaiter.waitForUi(new JSONObject()
                    .put("package", launched.optString("package"))
                    .put("timeout_ms", args.optLong("timeout_ms", 60_000))));
        }
        return launched;
    }

    JSONArray list() {
        String activePackage = "";
        String activeApk = "";
        boolean activeRunning = false;
        try {
            JSONObject session = McpVmGateway.status().getJSONObject("session");
            activePackage = session.optString("package", "");
            activeApk = session.optString("apk", "");
            activeRunning = session.optBoolean("running", false);
        } catch (Throwable ignored) {
            // Package listing remains useful while the VM activity is restarting.
        }
        JSONArray packages = new JSONArray();
        for (ApkEntry entry : catalog.scan()) {
            boolean active = activeRunning && (!activeApk.isEmpty()
                    ? activeApk.equals(entry.apk.getName())
                    : !activePackage.isEmpty() && activePackage.equals(entry.packageName));
            packages.put(McpVmGateway.packageJson(entry, active));
        }
        return packages;
    }

    JSONObject info(JSONObject args) throws Exception {
        ApkEntry entry = requireEntry(McpArgs.stringArg(args, "package", "name"));
        return McpVmGateway.packageJson(entry, isActive(entry));
    }

    JSONObject pull(JSONObject args) throws Exception {
        ApkEntry entry = requireEntry(McpArgs.stringArg(args, "package", "name"));
        long maxBytes = Math.max(1, Math.min(128L * 1024 * 1024,
                args.optLong("max_bytes", 64L * 1024 * 1024)));
        if (entry.apk.length() > maxBytes) {
            throw new IllegalArgumentException("APK exceeds max_bytes: " + entry.apk.length());
        }
        byte[] bytes = java.nio.file.Files.readAllBytes(entry.apk.toPath());
        return McpVmGateway.packageJson(entry, isActive(entry))
                .put("size", bytes.length)
                .put("apk_base64", Base64.encodeToString(bytes, Base64.NO_WRAP));
    }

    JSONObject remove(JSONObject args) throws Exception {
        String target = McpArgs.stringArg(args, "package", "name");
        ApkEntry entry = McpVmGateway.findPackageOrName(catalog, target);
        if (entry == null) {
            File apk = new File(catalog.appsDir(), safeName(target));
            if (!apk.isFile()) throw new IllegalArgumentException("package not found: " + target);
            entry = catalog.entry(apk);
        }
        boolean active = isActive(entry);
        if (active) stop(entry.apk.getName());
        if (!catalog.remove(entry)) {
            throw new IllegalStateException("failed to remove " + entry.apk.getName());
        }
        return McpVmGateway.packageJson(entry, active)
                .put("removed", true)
                .put("was_running", active);
    }

    JSONObject stop(String target) throws Exception {
        JSONObject value = McpVmGateway.stop(target);
        if (value.optBoolean("was_running", false)) {
            waitForSessionStopped(15_000);
            value.put("stopped", true);
        } else {
            value.put("stopped", false);
        }
        return value;
    }

    static String safeName(String name) {
        String base = new File(name == null ? "" : name).getName()
                .replaceAll("[^A-Za-z0-9._-]", "_");
        if (base.isEmpty()) base = "uploaded.apk";
        if (!base.toLowerCase(Locale.ROOT).endsWith(".apk")) base += ".apk";
        return base;
    }

    private ApkEntry findReplacementTarget(File source, boolean replace) {
        if (!replace) return null;
        try {
            android.content.pm.PackageInfo archive =
                    context.getPackageManager().getPackageArchiveInfo(
                            source.getAbsolutePath(), 0);
            return archive == null || archive.packageName == null
                    ? null : catalog.findByPackage(archive.packageName);
        } catch (Throwable ignored) {
            return null;
        }
    }

    private void stopPreviousPackage(ApkEntry previous) throws Exception {
        try {
            JSONObject session = McpVmGateway.status().getJSONObject("session");
            if (previous.apk.getName().equals(session.optString("apk", ""))
                    && session.optBoolean("running", false)) {
                stop(previous.apk.getName());
            }
        } catch (IllegalStateException ignored) {
            // Replacing an installed file remains valid while the UI is detached.
        }
    }

    private boolean isActive(ApkEntry entry) {
        try {
            JSONObject session = McpVmGateway.status().getJSONObject("session");
            return session.optBoolean("running", false)
                    && entry.apk.getName().equals(session.optString("apk", ""));
        } catch (Throwable ignored) {
            return false;
        }
    }

    private ApkEntry requireEntry(String target) {
        if (target.isEmpty()) throw new IllegalArgumentException("package or name is required");
        ApkEntry entry = McpVmGateway.findPackageOrName(catalog, target);
        if (entry == null) throw new IllegalArgumentException("package not found: " + target);
        return entry;
    }

    private void waitForSessionStopped(long timeoutMs) throws Exception {
        long deadline = System.currentTimeMillis() + timeoutMs;
        while (System.currentTimeMillis() < deadline) {
            JSONObject session = McpVmGateway.status().getJSONObject("session");
            if (!session.optBoolean("running", false)
                    && !session.optBoolean("native_session", false)) {
                return;
            }
            Thread.sleep(100);
        }
        throw new IllegalStateException("timed out waiting for VM app to stop");
    }

}
