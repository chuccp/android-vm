package com.dexvm.host;

/** One app task owned by the VM's internal app-process manager. */
final class GuestAppTask {
    final ApkEntry entry;
    volatile int processId;
    volatile String state = "created";
    volatile String report = "";
    volatile int windowWidth = 720;
    volatile int windowHeight = 1600;

    GuestAppTask(ApkEntry entry) {
        this.entry = entry;
    }

    String apkPath() {
        return entry.apk.getAbsolutePath();
    }

    boolean hasLiveProcess() {
        int id = processId;
        if (id <= 0) return false;
        try {
            return NativeBridge.nativeAppProcessIsRunning(id);
        } catch (Throwable ignored) {
            return false;
        }
    }
}
