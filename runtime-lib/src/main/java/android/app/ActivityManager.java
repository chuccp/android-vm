package android.app;

import android.content.ComponentName;
import android.content.pm.ActivityInfo;

import java.util.ArrayList;
import java.util.List;

/**
 * Minimal AOSP android.app.ActivityManager surface.
 *
 * <p>Libraries such as Glide read the memory class while building their image
 * pipelines; the target app also uses task/process queries for its own
 * scheduling. The VM has no real task manager, so the informational methods
 * return stable conservative values and the task/process lists are empty.
 */
public class ActivityManager {

    public static class RunningTaskInfo {
        public int id;
        public int taskId;
        public ComponentName baseActivity;
        public ComponentName topActivity;
        public ComponentName origActivity;
        public int numActivities;
        public int numRunning;
        public boolean isRunning;
        public CharSequence description;
    }

    public static class RunningAppProcessInfo {
        public static final int IMPORTANCE_FOREGROUND = 100;
        public static final int IMPORTANCE_FOREGROUND_SERVICE = 125;
        public static final int IMPORTANCE_TOP_SLEEPING = 325;
        public static final int IMPORTANCE_VISIBLE = 200;
        public static final int IMPORTANCE_PERCEPTIBLE = 230;
        public static final int IMPORTANCE_SERVICE = 300;
        public static final int IMPORTANCE_CANT_SAVE_STATE = 350;
        public static final int IMPORTANCE_BACKGROUND = 400;
        public static final int IMPORTANCE_CACHED = 400;
        public static final int IMPORTANCE_EMPTY = 500;
        public static final int IMPORTANCE_GONE = 1000;

        public String processName;
        public int pid;
        public int uid;
        public int importance;
        public String[] pkgList;
        public int lru;

        public RunningAppProcessInfo() {
        }

        public RunningAppProcessInfo(String processName, int pid, String[] pkgList) {
            this.processName = processName;
            this.pid = pid;
            this.pkgList = pkgList;
        }
    }

    public static class RunningServiceInfo {
        public ComponentName service;
        public int pid;
        public boolean foreground;
    }

    /** AOSP ActivityManager.ProcessErrorStateInfo：崩溃/ANR 进程快照。 */
    public static class ProcessErrorStateInfo {
        public static final int NO_ERROR = 0;
        public static final int CRASHED = 1;
        public static final int ANR = 2;

        public int condition;
        public String processName;
        public int pid;
        public int uid;
        public String tag;
        public String shortMsg;
        public String longMsg;
        public String stackTrace;
    }

    public static class MemoryInfo {
        public long availMem;
        public long totalMem;
        public long threshold;
        public boolean lowMemory;
    }

    public ActivityManager() {
    }

    /** Size of the normal application heap in MiB. */
    public int getMemoryClass() {
        return 256;
    }

    /** AOSP ActivityManager.getDeviceConfigurationInfo()（GLES 能力描述）。 */
    public android.content.pm.ConfigurationInfo getDeviceConfigurationInfo() {
        android.content.pm.ConfigurationInfo info = new android.content.pm.ConfigurationInfo();
        // 取宿主设备真实 GLES 版本（ro.opengles.version，十进制整数）。此前硬编码
        // 3.2 会让地图引擎尝试创建 ES3.2 上下文，在只支持 3.1 的设备（含模拟器）
        // 上 EGL_BAD_CONFIG 失败 → 地图空白。
        int version = 0;
        String raw = android.content.VmContext.getSystemProperty("ro.opengles.version", "");
        if (raw != null && !raw.isEmpty()) {
            try {
                version = raw.startsWith("0x") || raw.startsWith("0X")
                        ? Integer.parseInt(raw.substring(2), 16)
                        : Integer.parseInt(raw);
            } catch (NumberFormatException ignored) {
                version = 0;
            }
        }
        if (version == 0) version = 0x30001;
        info.reqGlEsVersion = version;
        return info;
    }

    /** AOSP ActivityManager.getProcessMemoryInfo()：按 pid 返回内存快照。 */
    public android.os.Debug.MemoryInfo[] getProcessMemoryInfo(int[] pids) {
        if (pids == null) return new android.os.Debug.MemoryInfo[0];
        android.os.Debug.MemoryInfo[] result = new android.os.Debug.MemoryInfo[pids.length];
        for (int i = 0; i < pids.length; i++) {
            android.os.Debug.MemoryInfo info = new android.os.Debug.MemoryInfo();
            android.os.Debug.getMemoryInfo(info);
            result[i] = info;
        }
        return result;
    }

    /** Size of the large application heap in MiB. */
    public int getLargeMemoryClass() {
        return 512;
    }

    public boolean isLowRamDevice() {
        return false;
    }

    public int getLauncherLargeIconSize() {
        return 96;
    }

    /**
     * 当前进程最近前台 Activity 组件（生命周期驱动在 Activity 切到前台时同步；
     * 等价 AMS ActivityTaskManagerService 的 top-resumed 记录）。Android 5.0+
     * 的 getRunningTasks 只返回调用方自己的任务，因此这里投影为本进程一个任务。
     */
    public static volatile String sTopPackage;
    public static volatile String sTopClass;

    public List<RecentTaskInfo> getRecentTasks(int maxNum, int flags) {
        return new ArrayList<RecentTaskInfo>();
    }

    public List<RunningTaskInfo> getRunningTasks(int maxNum) {
        ArrayList<RunningTaskInfo> result = new ArrayList<>();
        if (maxNum <= 0) return result;
        String pkg = sTopPackage;
        if (pkg == null || pkg.isEmpty()) pkg = ActivityThread.currentPackageName();
        if (pkg == null || pkg.isEmpty()) return result;
        String cls = sTopClass;
        ComponentName top = (cls != null && !cls.isEmpty())
                ? new ComponentName(pkg, cls) : null;
        RunningTaskInfo info = new RunningTaskInfo();
        info.id = 1;
        info.taskId = 1;
        info.baseActivity = top;
        info.topActivity = top;
        info.origActivity = top;
        info.numActivities = 1;
        info.numRunning = 1;
        info.isRunning = true;
        info.description = pkg;
        result.add(info);
        return result;
    }

    public List<RunningServiceInfo> getRunningServices(int maxNum) {
        return new ArrayList<RunningServiceInfo>();
    }

    public List<RunningAppProcessInfo> getRunningAppProcesses() {
        ArrayList<RunningAppProcessInfo> result = new ArrayList<>();
        String packageName = ActivityThread.currentPackageName();
        if (packageName == null || packageName.isEmpty()) return result;
        // 当前进程名按顶部 Activity 的 manifest android:process 投影（AOSP 中
        // 声明了 android:process 的 Activity 运行在对应进程，例如 :safemode）。
        String procName = packageName;
        String topClass = sTopClass;
        if (topClass != null && !topClass.isEmpty()) {
            try {
                Application app = ActivityThread.currentApplication();
                if (app != null) {
                    ActivityInfo ai = app.getPackageManager().getActivityInfo(
                            new ComponentName(packageName, topClass), 0);
                    if (ai != null && ai.processName != null && !ai.processName.isEmpty()) {
                        procName = ai.processName;
                    }
                }
            } catch (Throwable ignored) {
            }
        }
        int uid = android.os.Process.myUid();
        int pid = android.os.Process.myPid();
        RunningAppProcessInfo main = new RunningAppProcessInfo(
                procName, pid, new String[]{packageName});
        main.uid = uid;
        main.importance = RunningAppProcessInfo.IMPORTANCE_FOREGROUND;
        result.add(main);
        String workerName = procName + ":worker";
        RunningAppProcessInfo worker = new RunningAppProcessInfo(
                workerName, pid + 1, new String[]{packageName});
        worker.uid = uid;
        worker.importance = RunningAppProcessInfo.IMPORTANCE_BACKGROUND;
        result.add(worker);
        return result;
    }

    public void setWatchHeapLimit(long pssSize) {
    }

    public void clearWatchHeapLimit() {
    }

    public long getWatchHeapLimit() {
        return -1;
    }

    public void killBackgroundProcesses(String packageName) {
    }

    /**
     * AOSP ActivityManager.setProcessStateSummary(byte[])（API 28+）：
     * 应用进程可向系统保存一段任意状态的摘要（崩溃恢复/诊断用）。VM 没有
     * 系统服务侧进程记录，按无持久化语义接收并忽略，避免直接 NoSuchMethodError。
     */
    public void setProcessStateSummary(byte[] state) {
    }

    /**
     * AOSP getProcessesInErrorState：处于崩溃/ANR 状态的进程列表。
     *
     * <p>VM 内只有一个 guest 进程且无系统级错误状态表，返回空列表（不伪造条目）。
     */
    public List<ProcessErrorStateInfo> getProcessesInErrorState() {
        return new ArrayList<ProcessErrorStateInfo>();
    }

    /**
     * AOSP getHistoricalProcessExitReasons（API 30+）：进程退出原因历史。
     *
     * <p>VM 不保留退出历史，返回空列表；不伪造退出记录。
     */
    public List<ApplicationExitInfo> getHistoricalProcessExitReasons(String packageName,
                                                                     int pid, int maxNum) {
        return new ArrayList<ApplicationExitInfo>();
    }

    /**
     * AOSP getHistoricalProcessStartReasons(int)（API 34+）：进程启动原因历史。
     * VM 不保留系统侧进程启动记录，返回空列表（不伪造条目）。
     */
    public List<ApplicationStartInfo> getHistoricalProcessStartReasons(int maxNum) {
        return new ArrayList<ApplicationStartInfo>();
    }

    public void getMemoryInfo(MemoryInfo outInfo) {
        if (outInfo == null) return;
        // Matches the guest-visible /proc/meminfo MemTotal (2,531,992 KB).
        outInfo.totalMem = 2531992L * 1024L;
        outInfo.availMem = 979107840L;
        outInfo.threshold = outInfo.totalMem / 8;
        outInfo.lowMemory = false;
    }

    public static void getMyMemoryState(RunningAppProcessInfo outState) {
        if (outState == null) return;
        outState.importance = RunningAppProcessInfo.IMPORTANCE_FOREGROUND;
        outState.pid = android.os.Process.myPid();
        outState.uid = android.os.Process.myUid();
        String packageName = ActivityThread.currentPackageName();
        outState.processName = ActivityThread.currentProcessName();
        if (packageName != null) outState.pkgList = new String[]{packageName};
    }

    public class AppTask {


        public AppTask() {
        }

        public void finishAndRemoveTask() {
        }

        public android.app.ActivityManager.RecentTaskInfo getTaskInfo() {
            return null;
        }

        public void moveToFront() {
        }

        public void startActivity(android.content.Context a0, android.content.Intent a1, android.os.Bundle a2) {
        }

        public void setExcludeFromRecents(boolean a0) {
        }
    }

    public class RecentTaskInfo extends android.app.TaskInfo implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;
        public int affiliatedTaskId = 0;
        public java.lang.CharSequence description = null;
        public int id = 0;
        public int persistentId = 0;

        public RecentTaskInfo() {
        }

        public int describeContents() {
            return 0;
        }

        public void readFromParcel(android.os.Parcel a0) {
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }
    }

    public static class TaskDescription implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public TaskDescription(java.lang.String a0, int a1, int a2) {
        }

        public TaskDescription(java.lang.String a0, int a1) {
        }

        public TaskDescription(java.lang.String a0) {
        }

        public TaskDescription() {
        }

        public TaskDescription(java.lang.String a0, android.graphics.Bitmap a1, int a2) {
        }

        public TaskDescription(java.lang.String a0, android.graphics.Bitmap a1) {
        }

        public TaskDescription(android.app.ActivityManager.TaskDescription a0) {
        }

        public java.lang.String getLabel() {
            return null;
        }

        public android.graphics.Bitmap getIcon() {
            return null;
        }

        public int getPrimaryColor() {
            return 0;
        }

        public int getBackgroundColor() {
            return 0;
        }

        public int getStatusBarColor() {
            return 0;
        }

        public int getNavigationBarColor() {
            return 0;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public void readFromParcel(android.os.Parcel a0) {
        }

        public java.lang.String toString() {
            return null;
        }

        public int hashCode() {
            return 0;
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }

        public static final class Builder {
            private final TaskDescription mDescription = new TaskDescription();

            public Builder() {
            }

            public android.app.ActivityManager.TaskDescription.Builder setLabel(java.lang.String a0) {
                return this;
            }

            public android.app.ActivityManager.TaskDescription.Builder setIcon(int a0) {
                return this;
            }

            public android.app.ActivityManager.TaskDescription.Builder setPrimaryColor(int a0) {
                return this;
            }

            public android.app.ActivityManager.TaskDescription.Builder setBackgroundColor(int a0) {
                return this;
            }

            public android.app.ActivityManager.TaskDescription.Builder setStatusBarColor(int a0) {
                return this;
            }

            public android.app.ActivityManager.TaskDescription.Builder setNavigationBarColor(int a0) {
                return this;
            }

            public android.app.ActivityManager.TaskDescription build() {
                return mDescription;
            }
        }
    }

    public List<AppTask> getAppTasks() {
        return new ArrayList<AppTask>();
    }
}
