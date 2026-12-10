package com.dexvm.host.diagnostics;

import android.content.Context;
import android.util.Log;

import com.dexvm.host.NativeBridge;
import com.dexvm.host.catalog.AssetInstaller;
import com.dexvm.host.platform.TlsBridge;
import com.dexvm.host.runtime.HostServiceSnapshot;

/** Blocking device diagnostic entry points; callers own threading and UI updates. */
public final class DiagnosticsRunner {
    public static String runZhihu(Context context, String apkPath) {
        try {
            HostServiceSnapshot.push(context);
            String runtime = AssetInstaller.install(context, "runtime.dex");
            return NativeBridge.nativeRunExam(runtime, apkPath);
        } catch (Throwable t) {
            return "error: " + t;
        }
    }

    public static String runTls(Context context, String host) {
        try {
            TlsBridge.start();
            String runtime = AssetInstaller.install(context, "runtime.dex");
            return NativeBridge.nativeRunTlsSelfTest(runtime, host);
        } catch (Throwable t) {
            return "FAIL " + t;
        }
    }

    public static void log(String tag, String text, String doneMark) {
        final int chunk = 3000;
        for (int i = 0; i < text.length(); i += chunk) {
            Log.i(tag, text.substring(i, Math.min(text.length(), i + chunk)));
        }
        Log.i(tag, doneMark);
    }

    private DiagnosticsRunner() {
    }
}
