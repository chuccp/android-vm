package android.app;

import android.content.ComponentName;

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
        public ComponentName baseActivity;
        public ComponentName topActivity;
        public int numActivities;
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

    public List<RunningTaskInfo> getRunningTasks(int maxNum) {
        return new ArrayList<RunningTaskInfo>();
    }

    public List<RunningServiceInfo> getRunningServices(int maxNum) {
        return new ArrayList<RunningServiceInfo>();
    }

    public List<RunningAppProcessInfo> getRunningAppProcesses() {
        ArrayList<RunningAppProcessInfo> result = new ArrayList<>();
        String packageName = ActivityThread.currentPackageName();
        if (packageName == null || packageName.isEmpty()) return result;
        int uid = android.os.Process.myUid();
        int pid = android.os.Process.myPid();
        RunningAppProcessInfo main = new RunningAppProcessInfo(
                packageName, pid, new String[]{packageName});
        main.uid = uid;
        main.importance = RunningAppProcessInfo.IMPORTANCE_FOREGROUND;
        result.add(main);
        String workerName = packageName + ":worker";
        RunningAppProcessInfo worker = new RunningAppProcessInfo(
                workerName, pid + 1, new String[]{packageName});
        worker.uid = uid;
        worker.importance = RunningAppProcessInfo.IMPORTANCE_BACKGROUND;
        result.add(worker);
        return result;
    }

    public void killBackgroundProcesses(String packageName) {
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
}
