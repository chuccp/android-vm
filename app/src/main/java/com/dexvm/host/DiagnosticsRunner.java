package com.dexvm.host;

import android.content.Context;
import android.util.Log;

/** Blocking device diagnostic entry points; callers own threading and UI updates. */
final class DiagnosticsRunner {
    static String runZhihu(Context context, String apkPath) {
        try {
            HostServiceSnapshot.push(context);
            String runtime = AssetInstaller.install(context, "runtime.dex");
            return NativeBridge.nativeRunExam(runtime, apkPath);
        } catch (Throwable t) {
            return "error: " + t;
        }
    }

    static String runTls(Context context, String host) {
        try {
            TlsBridge.start();
            String runtime = AssetInstaller.install(context, "runtime.dex");
            return NativeBridge.nativeRunTlsSelfTest(runtime, host);
        } catch (Throwable t) {
            return "FAIL " + t;
        }
    }

    static String runTarget(Context context, String roundSelector) {
        try {
            HostServiceSnapshot.push(context);
            String runtime = AssetInstaller.install(context, "runtime.dex");
            String apk = AssetInstaller.install(context, "target-app-debug.apk");
            return NativeBridge.nativeRunTargetExam(runtime, apk, roundSelector);
        } catch (Throwable t) {
            return "error: " + t;
        }
    }

    static void log(String tag, String text, String doneMark) {
        final int chunk = 3000;
        for (int i = 0; i < text.length(); i += chunk) {
            Log.i(tag, text.substring(i, Math.min(text.length(), i + chunk)));
        }
        Log.i(tag, doneMark);
    }

    private DiagnosticsRunner() {
    }
}
