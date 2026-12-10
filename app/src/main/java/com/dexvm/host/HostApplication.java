package com.dexvm.host;

import android.app.Application;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.util.Log;

import com.dexvm.host.catalog.ApkCatalog;
import com.dexvm.host.viewlib.HostClassSource;
import com.dexvm.host.platform.FontBridge;
import com.dexvm.host.platform.SkiaPathBridge;
import com.dexvm.host.platform.TlsBridge;
import com.dexvm.host.runtime.GuestSessionCoordinator;
import com.dexvm.host.runtime.GuestSessionGateway;

/**
 * Process-scoped host services. Activity and Service objects obtain the same
 * catalog and native session gateway from here instead of owning independent
 * copies of process state.
 */
public final class HostApplication extends Application {
    private static final String TAG = "DexVmHostApp";
    private static volatile HostApplication instance;
    private ApkCatalog catalog;
    private final GuestSessionCoordinator sessionCoordinator = new GuestSessionCoordinator();
    private boolean hostWorkersStarted;

    @Override
    public void onCreate() {
        super.onCreate();
        instance = this;
    }

    public static HostApplication from(Context context) {
        Context appContext = context.getApplicationContext();
        if (!(appContext instanceof HostApplication)) {
            throw new IllegalStateException("HostApplication is not installed");
        }
        return (HostApplication) appContext;
    }

    public synchronized ApkCatalog catalog() {
        if (catalog == null) catalog = new ApkCatalog(this);
        return catalog;
    }

    public static ApkCatalog catalog(Context context) {
        return from(context).catalog();
    }

    public static GuestSessionGateway sessionGateway() {
        HostApplication app = instance;
        return app == null ? null : app.sessionCoordinator.current();
    }

    public GuestSessionCoordinator sessionCoordinator() {
        return sessionCoordinator;
    }

    public synchronized void startHostWorkers() {
        if (hostWorkersStarted) return;
        hostWorkersStarted = true;
        startHostWorker("TLS", TlsBridge::start);
        startHostWorker("font", FontBridge::start);
        startHostWorker("Skia path", SkiaPathBridge::start);
        if ((getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0) {
            new Thread(() -> {
                try {
                    Log.i("DexVmHostViewBridge",
                            NativeBridge.nativeRunHostViewBridgeProbe());
                } catch (Throwable error) {
                    Log.e("DexVmHostViewBridge", "narrow bridge probe failed", error);
                }
            }, "dexvm-host-view-probe").start();
        }
        try {
            String hostClassSource = HostClassSource.prepare(this);
            NativeBridge.nativeSetHostClassSource(
                    hostClassSource, "Lcom/dexvm/host/bridge/");
        } catch (Throwable error) {
            Log.e(TAG, "host View overlay unavailable", error);
        }
    }

    private static void startHostWorker(String name, Runnable start) {
        try {
            start.run();
        } catch (Throwable error) {
            Log.e(TAG, name + " host worker start failed", error);
        }
    }
}
