package android.os;

/** Minimal android.os.Debug facade backed by the VM runtime seam. */
public final class Debug {
    private Debug() {
    }

    public static boolean isDebuggerConnected() {
        return VmDebug.isDebuggerConnected();
    }

    public static boolean waitingForDebugger() {
        return VmDebug.waitingForDebugger();
    }

    public static void waitForDebugger() {}

    public static long threadCpuTimeNanos() {
        return System.nanoTime();
    }

    public static long getNativeHeapSize() {
        Runtime rt = Runtime.getRuntime();
        return rt.totalMemory();
    }

    public static long getNativeHeapAllocatedSize() {
        Runtime rt = Runtime.getRuntime();
        return rt.totalMemory() - rt.freeMemory();
    }

    public static long getNativeHeapFreeSize() {
        Runtime rt = Runtime.getRuntime();
        return rt.freeMemory();
    }

    public static long getPss() {
        return 0;
    }

    /** AOSP Debug.getRuntimeStat()：返回运行时统计项（无对应后端时按 0 上报）。 */
    public static String getRuntimeStat(String statName) {
        if (statName == null || statName.isEmpty()) return null;
        return "0";
    }

    public static java.util.Map<String, String> getRuntimeStats() {
        return new java.util.HashMap<String, String>();
    }

    public static void getMemoryInfo(MemoryInfo memoryInfo) {
        if (memoryInfo == null) return;
        memoryInfo.dalvikPss = 0;
        memoryInfo.nativePss = 0;
        memoryInfo.otherPss = 0;
        memoryInfo.totalPss = 0;
    }

    public static void startMethodTracing() {}
    public static void startMethodTracing(String tracePath) {}
    public static void startMethodTracing(String tracePath, int bufferSize) {}
    public static void startMethodTracing(String tracePath, int bufferSize, int flags) {}
    public static void stopMethodTracing() {}
    public static void startAllocCounting() {}
    public static void stopAllocCounting() {}

    public static class MemoryInfo implements android.os.Parcelable {
        public int dalvikPss;
        public int dalvikSwappablePss;
        public int dalvikSharedDirty;
        public int dalvikPrivateDirty;
        public int dalvikSharedClean;
        public int dalvikPrivateClean;
        public int dalvikSwappedOut;
        public int dalvikSwappedOutPss;
        public int nativePss;
        public int nativeSwappablePss;
        public int nativeSharedDirty;
        public int nativePrivateDirty;
        public int nativeSharedClean;
        public int nativePrivateClean;
        public int nativeSwappedOut;
        public int nativeSwappedOutPss;
        public int otherPss;
        public int otherSwappablePss;
        public int otherSharedDirty;
        public int otherPrivateDirty;
        public int otherSharedClean;
        public int otherPrivateClean;
        public int otherSwappedOut;
        public int otherSwappedOutPss;
        public int totalPss;
        public int totalSwappablePss;
        public int totalSharedDirty;
        public int totalPrivateDirty;
        public int totalSharedClean;
        public int totalPrivateClean;
        public int totalSwappedOut;
        public int totalSwappedOutPss;
        public boolean hasSwappedOutPss;

        public MemoryInfo() {}

        public int getTotalPss() { return totalPss; }
        public int getTotalUss() { return totalPrivateClean + totalPrivateDirty; }
        public int getTotalPrivateDirty() { return totalPrivateDirty; }
        public int getTotalPrivateClean() { return totalPrivateClean; }
        public int getTotalSharedDirty() { return totalSharedDirty; }
        public int getTotalSharedClean() { return totalSharedClean; }
        public int getTotalSwappablePss() { return totalSwappablePss; }
        public String getMemoryStats(int[] stat) { return null; }

        /** AOSP API 23+：内存分类统计映射；未采集字段按 0 投影。 */
        public java.util.Map<String, String> getMemoryStats() {
            java.util.Map<String, String> map = new java.util.HashMap<>();
            map.put("pss", String.valueOf(totalPss));
            map.put("uss", String.valueOf(getTotalUss()));
            map.put("swappable-pss", String.valueOf(totalSwappablePss));
            map.put("private-dirty", String.valueOf(totalPrivateDirty));
            map.put("private-clean", String.valueOf(totalPrivateClean));
            map.put("shared-dirty", String.valueOf(totalSharedDirty));
            map.put("shared-clean", String.valueOf(totalSharedClean));
            map.put("swapped-out", String.valueOf(totalSwappedOut));
            map.put("swapped-out-pss", String.valueOf(totalSwappedOutPss));
            map.put("native-pss", String.valueOf(nativePss));
            map.put("native-private-dirty", String.valueOf(nativePrivateDirty));
            map.put("native-private-clean", String.valueOf(nativePrivateClean));
            map.put("native-shared-dirty", String.valueOf(nativeSharedDirty));
            map.put("native-shared-clean", String.valueOf(nativeSharedClean));
            map.put("runtime-pss", String.valueOf(dalvikPss));
            map.put("runtime-private-dirty", String.valueOf(dalvikPrivateDirty));
            map.put("runtime-private-clean", String.valueOf(dalvikPrivateClean));
            map.put("runtime-shared-dirty", String.valueOf(dalvikSharedDirty));
            map.put("runtime-shared-clean", String.valueOf(dalvikSharedClean));
            return map;
        }

        public String getMemoryStat(String name) {
            if (name == null) return null;
            return getMemoryStats().get(name);
        }

        public boolean getMemoryStat(String name, java.util.Map<String, String> stats) {
            if (name == null || stats == null) return false;
            String value = getMemoryStats().get(name);
            if (value == null) return false;
            stats.put(name, value);
            return true;
        }
        public void setRunTime(long uptime, long elapsedRealtime) {}
        public void writeToParcel(android.os.Parcel dest, int flags) {
            dest.writeInt(dalvikPss);
            dest.writeInt(dalvikSwappablePss);
            dest.writeInt(dalvikSharedDirty);
            dest.writeInt(dalvikPrivateDirty);
            dest.writeInt(dalvikSharedClean);
            dest.writeInt(dalvikPrivateClean);
            dest.writeInt(dalvikSwappedOut);
            dest.writeInt(dalvikSwappedOutPss);
            dest.writeInt(nativePss);
            dest.writeInt(nativeSwappablePss);
            dest.writeInt(nativeSharedDirty);
            dest.writeInt(nativePrivateDirty);
            dest.writeInt(nativeSharedClean);
            dest.writeInt(nativePrivateClean);
            dest.writeInt(nativeSwappedOut);
            dest.writeInt(nativeSwappedOutPss);
            dest.writeInt(otherPss);
            dest.writeInt(otherSwappablePss);
            dest.writeInt(otherSharedDirty);
            dest.writeInt(otherPrivateDirty);
            dest.writeInt(otherSharedClean);
            dest.writeInt(otherPrivateClean);
            dest.writeInt(otherSwappedOut);
            dest.writeInt(otherSwappedOutPss);
            dest.writeInt(totalPss);
            dest.writeInt(totalSwappablePss);
            dest.writeInt(totalSharedDirty);
            dest.writeInt(totalPrivateDirty);
            dest.writeInt(totalSharedClean);
            dest.writeInt(totalPrivateClean);
            dest.writeInt(totalSwappedOut);
            dest.writeInt(totalSwappedOutPss);
            dest.writeInt(hasSwappedOutPss ? 1 : 0);
        }
        public int describeContents() { return 0; }
        public static final android.os.Parcelable.Creator<MemoryInfo> CREATOR =
                new android.os.Parcelable.Creator<MemoryInfo>() {
                    public MemoryInfo createFromParcel(android.os.Parcel in) {
                        MemoryInfo info = new MemoryInfo();
                        info.dalvikPss = in.readInt();
                        info.dalvikSwappablePss = in.readInt();
                        info.dalvikSharedDirty = in.readInt();
                        info.dalvikPrivateDirty = in.readInt();
                        info.dalvikSharedClean = in.readInt();
                        info.dalvikPrivateClean = in.readInt();
                        info.dalvikSwappedOut = in.readInt();
                        info.dalvikSwappedOutPss = in.readInt();
                        info.nativePss = in.readInt();
                        info.nativeSwappablePss = in.readInt();
                        info.nativeSharedDirty = in.readInt();
                        info.nativePrivateDirty = in.readInt();
                        info.nativeSharedClean = in.readInt();
                        info.nativePrivateClean = in.readInt();
                        info.nativeSwappedOut = in.readInt();
                        info.nativeSwappedOutPss = in.readInt();
                        info.otherPss = in.readInt();
                        info.otherSwappablePss = in.readInt();
                        info.otherSharedDirty = in.readInt();
                        info.otherPrivateDirty = in.readInt();
                        info.otherSharedClean = in.readInt();
                        info.otherPrivateClean = in.readInt();
                        info.otherSwappedOut = in.readInt();
                        info.otherSwappedOutPss = in.readInt();
                        info.totalPss = in.readInt();
                        info.totalSwappablePss = in.readInt();
                        info.totalSharedDirty = in.readInt();
                        info.totalPrivateDirty = in.readInt();
                        info.totalSharedClean = in.readInt();
                        info.totalPrivateClean = in.readInt();
                        info.totalSwappedOut = in.readInt();
                        info.totalSwappedOutPss = in.readInt();
                        info.hasSwappedOutPss = in.readInt() != 0;
                        return info;
                    }
                    public MemoryInfo[] newArray(int size) { return new MemoryInfo[size]; }
                };
    }
}
