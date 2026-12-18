package android.app.usage;

/**
 * Guest 侧 android.app.usage.StorageStatsManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class StorageStatsManager {

    public StorageStatsManager() {
    }

    public long getTotalBytes(java.util.UUID a0) {
        return 0L;
    }

    public long getFreeBytes(java.util.UUID a0) {
        return 0L;
    }

    public android.app.usage.StorageStats queryStatsForPackage(java.util.UUID a0, java.lang.String a1, android.os.UserHandle a2) {
        return null;
    }

    public android.app.usage.StorageStats queryStatsForUid(java.util.UUID a0, int a1) {
        return null;
    }

    public android.app.usage.StorageStats queryStatsForUser(java.util.UUID a0, android.os.UserHandle a1) {
        return null;
    }

    public android.app.usage.ExternalStorageStats queryExternalStatsForUser(java.util.UUID a0, android.os.UserHandle a1) {
        return null;
    }
}
