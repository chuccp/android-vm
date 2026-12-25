package com.nestvm.host.runtime;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.catalog.ApkEntry;
import com.nestvm.host.catalog.AppShortcut;

/** One app task owned by the VM's internal app-process manager. */
public final class AppTask {
    public enum TaskState {
        CREATED,
        STARTING,
        RUNNING,
        STOPPING,
        STOPPED,
        FAILED
    }

    public final ApkEntry entry;
    public volatile int processId;
    public volatile TaskState state = TaskState.CREATED;
    public volatile String report = "";
    public volatile boolean stopRequested;
    public volatile int windowWidth = 720;
    public volatile int windowHeight = 1600;
    /** 桌面快捷方式冷启动参数；由 AppTaskManager 在此次启动时消费。 */
    public volatile AppShortcut pendingShortcut;

    public AppTask(ApkEntry entry) {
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

    /**
     * 与重构前 isTaskAlive 判定保持一致：
     * STARTING 视为存活；STOPPING/STOPPED/FAILED 无效；其余按进程存活判断。
     */
    public boolean isAlive() {
        TaskState current = state;
        if (current == TaskState.STOPPING
                || current == TaskState.STOPPED
                || current == TaskState.FAILED) {
            return false;
        }
        if (current == TaskState.STARTING) return true;
        return hasLiveProcess();
    }
}
