package com.nestvm.host.runtime;

import android.content.Context;
import android.os.Handler;
import android.util.Log;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.catalog.ApkEntry;
import com.nestvm.host.catalog.AppShortcut;
import com.nestvm.host.diagnostics.DiagnosticsRunner;
import com.nestvm.host.platform.HostObjectBridge;
import com.nestvm.host.platform.TlsBridge;
import com.nestvm.host.runtime.AppTask.TaskState;

import java.util.ArrayList;
import java.util.Collection;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Owns the VM's internal app task table and the launch/finish/stop state
 * machine. UI activation and rendering stay in MainActivity through Listener.
 */
public final class AppTaskManager {
    private static final String TAG_OPEN = "NestVmOpen";

    public interface Listener {
        Context context();
        Handler handler();
        boolean isDestroyed();
        void onError(String message, Throwable error);
        void onProcessCreated(AppTask task, int processId);
        void onTaskFinished(AppTask task, String result, boolean wasActive,
                            boolean selfExited, boolean autoRelaunch, AppTask relaunched);
        void onSessionExitRequested();
        void onTasksChanged();
    }

    private final Listener listener;
    private final Map<String, AppTask> tasks = new LinkedHashMap<>();
    private volatile AppTask activeTask;

    public AppTaskManager(Listener listener) {
        this.listener = listener;
    }

    public AppTask getActiveTask() {
        return activeTask;
    }

    public void setActiveTask(AppTask task) {
        activeTask = task;
    }

    public AppTask get(String apkPath) {
        return tasks.get(apkPath);
    }

    public AppTask findOrCreate(ApkEntry entry) {
        String key = entry.apk.getAbsolutePath();
        AppTask task = tasks.get(key);
        // 正在退出/已结束的任务不复用：guest 线程可能还没退干净，不能把它当后台会话恢复；
        // 新建任务对象覆盖映射，旧任务的 finish 回调按对象身份不会影响新会话。
        if (task != null && (task.state == TaskState.STOPPING
                || task.state == TaskState.STOPPED || task.state == TaskState.FAILED)) {
            task = null;
        }
        if (task == null) {
            task = new AppTask(entry);
            tasks.put(key, task);
        }
        return task;
    }

    public AppTask createRelaunch(ApkEntry entry) {
        AppTask task = new AppTask(entry);
        tasks.put(task.apkPath(), task);
        return task;
    }

    public void remove(AppTask task) {
        if (task != null) tasks.remove(task.apkPath(), task);
    }

    public Collection<AppTask> allTasks() {
        return tasks.values();
    }

    public List<AppTask> aliveTasks() {
        List<AppTask> alive = new ArrayList<>();
        for (AppTask task : tasks.values()) {
            if (task.isAlive()) alive.add(task);
        }
        return alive;
    }

    public int liveTaskCount() {
        int count = 0;
        for (AppTask task : tasks.values()) {
            if (task.isAlive()) count++;
        }
        return count;
    }

    public boolean isAppBackgroundRunning(ApkEntry entry, boolean foregroundRunning) {
        if (entry == null || entry.apk == null) return false;
        AppTask task = tasks.get(entry.apk.getAbsolutePath());
        if (task == null || !task.isAlive()) return false;
        boolean foreground = foregroundRunning && activeTask == task;
        return !foreground;
    }

    /** Suspends the current foreground session before switching to another app. */
    public void suspendActiveForSwitch(AppTask next) {
        AppTask prev = activeTask;
        if (prev == null || prev == next) return;
        if (!prev.hasLiveProcess()) {
            prev.state = TaskState.STOPPED;
            prev.processId = 0;
            tasks.remove(prev.apkPath(), prev);
            return;
        }
        try {
            NativeBridge.nativeSuspendAppProcess(prev.processId);
        } catch (Throwable error) {
            listener.onError("挂起后台会话失败", error);
        }
        // 旧会话已挂起并释放 JIT 租约；随后让宿主 ART 回收切屏产生的大对象
        // （Scene/帧缓冲/旧画面 Bitmap），并在无输入窗口归还 native slab。
        HostHeapTrimmer.schedule(2500);
        HostHeapTrimmer.schedule(7000);
        HostHeapTrimmer.schedule(15000);
        HostHeapTrimmer.schedule(25000);
        if (prev.state != TaskState.STARTING) prev.state = TaskState.RUNNING;
    }

    public void stopTask(AppTask task) {
        if (task == null) return;
        task.stopRequested = true;
        task.state = TaskState.STOPPING;
        if (activeTask == task) {
            listener.onSessionExitRequested();
        } else if (task.processId > 0) {
            NativeBridge.nativeStopAppProcess(task.processId);
        }
        listener.onTasksChanged();
    }

    public void stopAll() {
        for (AppTask task : tasks.values()) {
            int id = task.processId;
            if (id > 0) {
                try {
                    NativeBridge.nativeStopAppProcess(id);
                } catch (Throwable ignored) {
                }
            }
        }
    }

    public void startOrResumeGuestTask(AppTask task) {
        if (task == null) return;
        if (task.processId > 0 && task.hasLiveProcess()) {
            NativeBridge.nativeSetActiveAppProcess(task.processId);
            NativeBridge.nativeSetAppProcessWindowSize(
                    task.processId, task.windowWidth, task.windowHeight);
            NativeBridge.nativeRequestAppProcessSnapshot(task.processId);
            listener.onProcessCreated(task, task.processId);
            return;
        }
        startGuestSession(task);
    }

    private void startGuestSession(final AppTask task) {
        if (task.state == TaskState.STARTING || task.state == TaskState.STOPPING) return;
        task.state = TaskState.STARTING;
        final String apkPath = task.apkPath();
        final String label = task.entry.label;
        final Context context = listener.context();
        final Handler handler = listener.handler();
        new Thread(null, () -> {
            String report;
            int processId = 0;
            try {
                TlsBridge.start();  // 幂等（桥接线程异常退出时兜底重启）
                HostObjectBridge.warmUp();
                HostServiceSnapshot.push(context);
                String runtimeDex = BridgeBoot.resolve(context);
                Log.i(TAG_OPEN, "boot dex=" + runtimeDex);
                processId = NativeBridge.nativeCreateAppProcess(context, runtimeDex, apkPath);
                if (processId <= 0) throw new IllegalStateException("无法创建 VM 应用进程");
                task.processId = processId;
                HostHeapTrimmer.schedule(9000);
                HostHeapTrimmer.schedule(18000);
                HostHeapTrimmer.schedule(35000);
                NativeBridge.nativeSetAppProcessWindowSize(
                        processId, task.windowWidth, task.windowHeight);
                if (task.stopRequested || task.state == TaskState.STOPPING) {
                    NativeBridge.nativeReleaseAppProcess(processId);
                    processId = 0;
                    report = "OK stopped";
                } else {
                    final int createdId = processId;
                    handler.post(() -> {
                        if (listener.isDestroyed()) return;
                        if (task.stopRequested || task.state == TaskState.STOPPING) {
                            NativeBridge.nativeStopAppProcess(createdId);
                            return;
                        }
                        listener.onProcessCreated(task, createdId);
                        // 若创建期间用户已切到另一个 app：本会话在后台继续启动，
                        // 不抢 active；切回时由恢复路径请求全量快照。
                    });
                    AppShortcut shortcut = task.pendingShortcut;
                    task.pendingShortcut = null;
                    if (shortcut != null) {
                        NativeBridge.nativeSetPendingLaunchIntent(apkPath, shortcut.action,
                                shortcut.data, shortcut.targetPackage, shortcut.targetClass);
                    } else {
                        NativeBridge.nativeSetPendingLaunchIntent(apkPath, "", "", "", "");
                    }
                    report = NativeBridge.nativeRunAppProcess(processId, runtimeDex, apkPath);
                }
            } catch (Throwable t) {
                report = "error: " + t;
            }
            final String result = report;
            final int completedId = processId;
            DiagnosticsRunner.log(TAG_OPEN, result, "RUN DONE");
            handler.post(() -> finishGuestTask(task, completedId, result));
        }, "nestvm-app-" + label, 32L * 1024 * 1024).start();
    }

    private void finishGuestTask(AppTask task, int processId, String result) {
        task.state = result != null && result.startsWith("OK") ? TaskState.STOPPED : TaskState.FAILED;
        task.report = result == null ? "" : result;
        boolean wasActive = activeTask == task;
        boolean guestSelfExited = false;
        boolean guestRelaunchRequested = false;
        if (processId > 0) {
            try {
                guestSelfExited = NativeBridge.nativeAppProcessSelfExited(processId);
            } catch (Throwable ignored) {
            }
            try {
                guestRelaunchRequested =
                        NativeBridge.nativeAppProcessRelaunchRequested(processId);
            } catch (Throwable ignored) {
            }
        }
        // AOSP 语义：进程先 startActivity 再 killProcess(self)（崩溃恢复/Welcome
        // 热重启）时，系统会在新进程中拉起挂起的 Activity。宿主此时自动重新冷启
        // 该应用，而不是停在旧进程最后一帧（旧帧已冻结，点击无响应）。
        boolean autoRelaunch = guestSelfExited && guestRelaunchRequested && wasActive;
        if (processId > 0) {
            try {
                NativeBridge.nativeReleaseAppProcess(processId);
            } catch (Throwable ignored) {
            }
        }
        task.processId = 0;
        tasks.remove(task.apkPath(), task);
        AppTask relaunched = null;
        if (!listener.isDestroyed() && wasActive && autoRelaunch) {
            activeTask = null;
            relaunched = createRelaunch(task.entry);
        }
        listener.onTaskFinished(task, result == null ? "" : result, wasActive,
                guestSelfExited, autoRelaunch, relaunched);
    }
}
