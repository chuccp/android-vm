package com.coke.target;

import android.util.Log;

import java.lang.reflect.Method;

/** Guest-side caller that never defines or links the host-only View class. */
public final class HostExternalClassProbe {
    private static final String HOST_VIEW_CLASS =
            "com.dexvm.host.external.HostOnlyProbeView";

    private HostExternalClassProbe() {
    }

    public static String run() {
        try {
            Class<?> bridge = Class.forName("android.view.VmHostClass");
            Method probe = bridge.getDeclaredMethod(
                    "probeHostViewClass", String.class);
            String result = String.valueOf(probe.invoke(null, HOST_VIEW_CLASS));
            Log.i("DexVmHostExternalClass", result);
            return result;
        } catch (Throwable error) {
            String result = "guest-error:" + error.getClass().getName()
                    + ":" + String.valueOf(error.getMessage());
            Log.i("DexVmHostExternalClass", result);
            return result;
        }
    }
}
