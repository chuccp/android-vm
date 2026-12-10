package com.dexvm.host.external;

import android.content.Context;
import android.view.View;

import com.dexvm.host.NativeBridge;

import java.lang.reflect.Constructor;
import java.lang.reflect.Method;

/**
 * Executes host-only external classes on a regular host ART worker thread.
 *
 * <p>The guest VM only sends a class name and receives a string result. The
 * class, object and method invocation never enter the VM heap.
 */
public final class HostClassBridge {
    private static boolean sStarted;
    private static Context sContext;

    private HostClassBridge() {
    }

    public static synchronized void start(Context context) {
        if (sStarted) return;
        sStarted = true;
        sContext = context.getApplicationContext();
        Thread worker = new Thread(HostClassBridge::workerLoop, "dexvm-host-class");
        worker.setDaemon(true);
        worker.start();
    }

    private static void workerLoop() {
        for (;;) {
            long id;
            try {
                id = NativeBridge.nativeHostClassNextRequest();
            } catch (Throwable ignored) {
                return;
            }
            if (id == 0) continue;
            String result;
            try {
                String className = NativeBridge.nativeHostClassRequestName(id);
                result = probe(className);
            } catch (Throwable error) {
                result = "host-error:" + error.getClass().getName() + ":"
                        + String.valueOf(error.getMessage());
            }
            try {
                NativeBridge.nativeHostClassComplete(id, result);
            } catch (Throwable ignored) {
                return;
            }
        }
    }

    private static String probe(String className) throws Exception {
        Class<?> type = Class.forName(className);
        if (!View.class.isAssignableFrom(type)) {
            throw new IllegalArgumentException(className + " is not a host View");
        }
        Constructor<?> constructor = type.getDeclaredConstructor(Context.class);
        constructor.setAccessible(true);
        Object view = constructor.newInstance(sContext);
        Method probe = type.getDeclaredMethod("probeHostViewMethod");
        probe.setAccessible(true);
        return String.valueOf(probe.invoke(view));
    }
}
