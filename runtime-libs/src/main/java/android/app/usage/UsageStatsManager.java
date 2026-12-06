package android.app.usage;

import java.util.ArrayList;
import java.util.List;

/** VM has no system usage-history database; the empty result is the public API view. */
public final class UsageStatsManager {
    public static final int INTERVAL_DAILY = 0;

    public List<UsageStats> queryUsageStats(int interval, long beginTime, long endTime) {
        return new ArrayList<UsageStats>();
    }
}
