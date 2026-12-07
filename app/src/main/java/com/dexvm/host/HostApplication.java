package com.dexvm.host;

import android.app.Application;
import android.content.Context;
import android.util.Log;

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

    static HostApplication from(Context context) {
        Context appContext = context.getApplicationContext();
        if (!(appContext instanceof HostApplication)) {
            throw new IllegalStateException("HostApplication is not installed");
        }
        return (HostApplication) appContext;
    }

    synchronized ApkCatalog catalog() {
        if (catalog == null) catalog = new ApkCatalog(this);
        return catalog;
    }

    static ApkCatalog catalog(Context context) {
        return from(context).catalog();
    }

    static GuestSessionGateway sessionGateway() {
        HostApplication app = instance;
        return app == null ? null : app.sessionCoordinator.current();
    }

    GuestSessionCoordinator sessionCoordinator() {
        return sessionCoordinator;
    }

    synchronized void startHostWorkers() {
        if (hostWorkersStarted) return;
        hostWorkersStarted = true;
        startHostWorker("TLS", TlsBridge::start);
        startHostWorker("font", FontBridge::start);
        startHostWorker("Skia path", SkiaPathBridge::start);
    }

    private static void startHostWorker(String name, Runnable start) {
        try {
            start.run();
        } catch (Throwable error) {
            Log.e(TAG, name + " host worker start failed", error);
        }
    }
}
