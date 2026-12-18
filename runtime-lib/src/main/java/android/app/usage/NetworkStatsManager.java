package android.app.usage;

/**
 * Guest 侧 android.app.usage.NetworkStatsManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class NetworkStatsManager {

    public NetworkStatsManager() {
    }

    public android.app.usage.NetworkStats.Bucket querySummaryForDevice(int a0, java.lang.String a1, long a2, long a3) {
        return null;
    }

    public android.app.usage.NetworkStats.Bucket querySummaryForUser(int a0, java.lang.String a1, long a2, long a3) {
        return null;
    }

    public android.app.usage.NetworkStats querySummary(int a0, java.lang.String a1, long a2, long a3) {
        return null;
    }

    public android.app.usage.NetworkStats queryDetailsForUid(int a0, java.lang.String a1, long a2, long a3, int a4) {
        return null;
    }

    public android.app.usage.NetworkStats queryDetailsForUidTag(int a0, java.lang.String a1, long a2, long a3, int a4, int a5) {
        return null;
    }

    public android.app.usage.NetworkStats queryDetailsForUidTagState(int a0, java.lang.String a1, long a2, long a3, int a4, int a5, int a6) {
        return null;
    }

    public android.app.usage.NetworkStats queryDetails(int a0, java.lang.String a1, long a2, long a3) {
        return null;
    }

    public void registerUsageCallback(int a0, java.lang.String a1, long a2, android.app.usage.NetworkStatsManager.UsageCallback a3) {
    }

    public void registerUsageCallback(int a0, java.lang.String a1, long a2, android.app.usage.NetworkStatsManager.UsageCallback a3, android.os.Handler a4) {
    }

    public void unregisterUsageCallback(android.app.usage.NetworkStatsManager.UsageCallback a0) {
    }

    public class UsageCallback {

        public UsageCallback() {
        }

        public void onThresholdReached(int a0, java.lang.String a1) {
        }
    }
}
