package com.coke.target;

import android.content.Context;
import android.util.Log;
import android.view.View;
import android.view.ViewGroup;

import java.lang.reflect.Constructor;

/** Loads a View class provided only by the host APK overlay dex. */
public final class HostExternalClassProbe {
    private static final String HOST_VIEW_CLASS =
            "com.dexvm.host.external.HostOnlyProbeView";

    private HostExternalClassProbe() {
    }

    public static View create(Context context) {
        try {
            Class<?> type = Class.forName(HOST_VIEW_CLASS);
            Constructor<?> constructor = type.getDeclaredConstructor(Context.class);
            View view = (View) constructor.newInstance(context);
            String result = String.valueOf(type.getMethod("probeHostViewMethod").invoke(view));
            Log.i("DexVmHostExternalClass", "linked:" + result);
            view.setOnClickListener(clicked -> {
                try {
                    String click = String.valueOf(
                            type.getMethod("probeHostViewMethod").invoke(clicked));
                    Log.i("DexVmHostExternalClass", "click:" + click);
                } catch (Throwable error) {
                    Log.i("DexVmHostExternalClass", "click-error:" + error);
                }
            });
            return view;
        } catch (Throwable error) {
            String result = "load-error:" + error.getClass().getName()
                    + ":" + String.valueOf(error.getMessage());
            Log.i("DexVmHostExternalClass", result);
            return null;
        }
    }
}
