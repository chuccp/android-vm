package com.nestvm.host.diagnostics;

import android.content.Context;
import android.util.Log;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.platform.TlsBridge;
import com.nestvm.host.runtime.BridgeBoot;
import com.nestvm.host.runtime.HostServiceSnapshot;

/** Blocking device diagnostic entry points; callers own threading and UI updates. */
public final class DiagnosticsRunner {
    public static String runZhihu(Context context, String apkPath) {
        try {
            HostServiceSnapshot.push(context);
            String runtime = BridgeBoot.resolve(context);
            return NativeBridge.nativeRunExam(runtime, apkPath);
        } catch (Throwable t) {
            return "error: " + t;
        }
    }

    public static String runTls(Context context, String host) {
        try {
            TlsBridge.start();
            String runtime = BridgeBoot.resolve(context);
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
