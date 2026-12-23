package com.nestvm.host.catalog;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.provider.DocumentsContract;
import android.widget.Toast;

import com.nestvm.host.mcp.McpImportClient;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/** Activity-facing APK catalog workflow: scan, SAF import and remove. */
public final class ApkCatalogController {
    public interface ScanListener {
        void onScanned();
    }

    public interface ImportListener {
        void onImported(String message);
    }

    private final Activity activity;
    private final ApkCatalog catalog;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final List<ApkEntry> entries = new ArrayList<>();
    private boolean scanning;
    private boolean refreshPending;

    public ApkCatalogController(Activity activity, ApkCatalog catalog) {
        this.activity = activity;
        this.catalog = catalog;
    }

    public List<ApkEntry> entries() {
        return entries;
    }

    public ApkCatalog catalog() {
        return catalog;
    }

    public void refresh(ScanListener listener) {
        if (scanning) {
            refreshPending = true;
            return;
        }
        scanning = true;
        new Thread(() -> {
            List<ApkEntry> scanned = catalog.scan();
            handler.post(() -> {
                entries.clear();
                entries.addAll(scanned);
                scanning = false;
                listener.onScanned();
                if (refreshPending) {
                    refreshPending = false;
                    refresh(listener);
                }
            });
        }, "nestvm-app-scan").start();
    }

    public void startImport(int requestCode) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("application/vnd.android.package-archive");
        intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI,
                Uri.parse("content://com.android.externalstorage.documents/"
                        + "document/primary%3ADownload"));
        try {
            activity.startActivityForResult(intent, requestCode);
        } catch (Throwable error) {
            Toast.makeText(activity, "无法打开文件选择器: " + error, Toast.LENGTH_LONG).show();
        }
    }

    public void handleImportResult(Intent data, ImportListener listener) {
        if (data == null || data.getData() == null) return;
        Uri uri = data.getData();
        new Thread(() -> {
            ApkCatalog.ImportResult imported;
            try {
                imported = McpImportClient.importUri(activity, uri);
            } catch (Throwable error) {
                imported = new ApkCatalog.ImportResult(null, "导入失败: " + error);
            }
            String message = imported.message;
            handler.post(() -> listener.onImported(message));
        }, "nestvm-app-import").start();
    }

    public void confirmRemove(ApkEntry entry, ScanListener listener) {
        new AlertDialog.Builder(activity)
                .setTitle("移除应用")
                .setMessage(entry.label + "\n从虚拟机中移除该 APK？")
                .setNegativeButton("取消", null)
                .setPositiveButton("移除", (dialog, which) -> {
                    if (catalog.remove(entry)) {
                        listener.onScanned();
                    } else {
                        Toast.makeText(activity, "移除失败", Toast.LENGTH_SHORT).show();
                    }
                })
                .show();
    }

    public ApkEntry findByNamePart(String part) {
        for (ApkEntry entry : entries) {
            if (entry.apk.getName().toLowerCase().contains(part.toLowerCase())) return entry;
        }
        File file = catalog.findByNamePart(part);
        return file == null ? null : catalog.entry(file);
    }

    public File appsFile(String filename) {
        return new File(catalog.appsDir(), new File(filename).getName());
    }
}
