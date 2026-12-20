package com.dexvm.host.runtime;

import com.dexvm.host.NativeBridge;
import com.dexvm.host.catalog.ApkEntry;

/** One app task owned by the VM's internal app-process manager. */
public final class GuestAppTask {
    public final ApkEntry entry;
    public volatile int processId;
    public volatile String state = "created";
    public volatile String report = "";
    public volatile boolean stopRequested;
    public volatile int windowWidth = 720;
    public volatile int windowHeight = 1600;

    public GuestAppTask(ApkEntry entry) {
        this.entry = entry;
    }

    public String apkPath() {
        return entry.apk.getAbsolutePath();
    }

    public boolean hasLiveProcess() {
        int id = processId;
        if (id <= 0) return false;
        try {
            return NativeBridge.nativeAppProcessIsRunning(id);
        } catch (Throwable ignored) {
            return false;
        }
    }
}
