package com.nestvm.host;

import android.app.Application;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.util.Log;

import com.nestvm.host.catalog.ApkCatalog;
import com.nestvm.host.platform.FontBridge;
import com.nestvm.host.platform.SkiaPathBridge;
import com.nestvm.host.platform.SqliteBridge;
import com.nestvm.host.platform.TlsBridge;
import com.nestvm.host.runtime.SessionCoordinator;
import com.nestvm.host.runtime.SessionGateway;
import com.nestvm.host.runtime.HostGmsBridge;

/**
 * Process-scoped host services. Activity and Service objects obtain the same
 * catalog and native session gateway from here instead of owning independent
 * copies of process state.
 */
public final class HostApplication extends Application {
    private static final String TAG = "NestVmHostApp";
    private static volatile HostApplication instance;
    private ApkCatalog catalog;
    private final SessionCoordinator sessionCoordinator = new SessionCoordinator();
    private boolean hostWorkersStarted;

    @Override
    public void onCreate() {
        super.onCreate();
        instance = this;
        HostGmsBridge.prefetch(this);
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

    public static SessionGateway sessionGateway() {
        HostApplication app = instance;
        return app == null ? null : app.sessionCoordinator.current();
    }

    public SessionCoordinator sessionCoordinator() {
        return sessionCoordinator;
    }

    public synchronized void startHostWorkers() {
        if (hostWorkersStarted) return;
        hostWorkersStarted = true;
        startHostWorker("TLS", TlsBridge::start);
        startHostWorker("font", FontBridge::start);
        startHostWorker("Skia path", SkiaPathBridge::start);
        startHostWorker("SQLite", SqliteBridge::start);
    }

    private static void startHostWorker(String name, Runnable start) {
        try {
            start.run();
        } catch (Throwable error) {
            Log.e(TAG, name + " host worker start failed", error);
        }
    }
}
