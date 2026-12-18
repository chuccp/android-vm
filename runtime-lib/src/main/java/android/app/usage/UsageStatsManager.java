package android.app.usage;

/**
 * Guest 侧 android.app.usage.UsageStatsManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class UsageStatsManager {

    public static final java.lang.String EXTRA_EVENT_ACTION = "android.app.usage.extra.EVENT_ACTION";
    public static final java.lang.String EXTRA_EVENT_CATEGORY = "android.app.usage.extra.EVENT_CATEGORY";
    public static final int INTERVAL_BEST = 4;
    public static final int INTERVAL_DAILY = 0;
    public static final int INTERVAL_MONTHLY = 2;
    public static final int INTERVAL_WEEKLY = 1;
    public static final int INTERVAL_YEARLY = 3;
    public static final int STANDBY_BUCKET_ACTIVE = 10;
    public static final int STANDBY_BUCKET_FREQUENT = 30;
    public static final int STANDBY_BUCKET_RARE = 40;
    public static final int STANDBY_BUCKET_RESTRICTED = 45;
    public static final int STANDBY_BUCKET_WORKING_SET = 20;

    public UsageStatsManager() {
    }

    public java.util.List queryUsageStats(int a0, long a1, long a2) {
        return null;
    }

    public java.util.List queryConfigurations(int a0, long a1, long a2) {
        return null;
    }

    public java.util.List queryEventStats(int a0, long a1, long a2) {
        return null;
    }

    public android.app.usage.UsageEvents queryEvents(long a0, long a1) {
        return null;
    }

    public android.app.usage.UsageEvents queryEvents(android.app.usage.UsageEventsQuery a0) {
        return null;
    }

    public android.app.usage.UsageEvents queryEventsForSelf(long a0, long a1) {
        return null;
    }

    public java.util.Map queryAndAggregateUsageStats(long a0, long a1) {
        return null;
    }

    public boolean isAppInactive(java.lang.String a0) {
        return false;
    }

    public int getAppStandbyBucket() {
        return 0;
    }
}
