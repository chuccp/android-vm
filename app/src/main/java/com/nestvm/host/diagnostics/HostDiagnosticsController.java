package com.nestvm.host.diagnostics;

import android.app.Activity;
import android.content.Intent;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.widget.Toast;

import com.nestvm.host.catalog.ApkCatalogController;
import com.nestvm.host.catalog.ApkEntry;

/** Intent-triggered host diagnostics: APK exam and TLS bridge self-test. */
public final class HostDiagnosticsController {
    public interface Listener {
        boolean isRunning();

        void beginRun(String title, String status);

        void finishRun(String label, String report);
    }

    private static final String TAG = "NestVmExam";
    private final Activity activity;
    private final ApkCatalogController catalog;
    private final Listener listener;
    private final Handler handler = new Handler(Looper.getMainLooper());

    public HostDiagnosticsController(
            Activity activity, ApkCatalogController catalog, Listener listener) {
        this.activity = activity;
        this.catalog = catalog;
        this.listener = listener;
    }

    public void handleIntent(Intent intent) {
        if (intent == null) return;
        if (intent.getBooleanExtra("run_tls_selftest", false)) {
            String host = intent.getStringExtra("tls_host");
            runTlsSelfTest(host == null || host.isEmpty() ? "example.com" : host);
            return;
        }
        if (intent.getBooleanExtra("run_exam", false)) runExam();
    }

    private void runExam() {
        ApkEntry entry = catalog.findByNamePart("zhihu");
        if (entry == null) {
            Toast.makeText(activity, "未导入知乎 APK（桌面 + 导入）", Toast.LENGTH_LONG).show();
            return;
        }
        if (listener.isRunning()) return;
        listener.beginRun("知乎考试", "运行中…");
        Log.i(TAG, "exam start");
        new Thread(() -> {
            String result = DiagnosticsRunner.runZhihu(activity, entry.apk.getAbsolutePath());
            handler.post(() -> {
                listener.finishRun("知乎考试", result);
                DiagnosticsRunner.log(TAG, result, "EXAM DONE");
            });
        }, "nestvm-exam").start();
    }

    private void runTlsSelfTest(String host) {
        if (listener.isRunning()) return;
        listener.beginRun("TLS 自检", "连接 " + host + "…");
        new Thread(() -> {
            String report = DiagnosticsRunner.runTls(activity, host);
            handler.post(() -> listener.finishRun("TLS 自检", report));
            DiagnosticsRunner.log("NestVmTlsSelfTest", report, "TLS SELFTEST DONE");
        }, "nestvm-tls-selftest").start();
    }
}
