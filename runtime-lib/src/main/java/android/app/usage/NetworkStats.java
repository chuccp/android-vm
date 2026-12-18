package android.app.usage;

/**
 * Guest 侧 android.app.usage.NetworkStats（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class NetworkStats implements java.lang.AutoCloseable {

    public NetworkStats() {
    }

    public void finalize() {
    }

    public boolean getNextBucket(android.app.usage.NetworkStats.Bucket a0) {
        return false;
    }

    public boolean hasNextBucket() {
        return false;
    }

    public void close() {
    }

    public class Bucket {

        public static final int DEFAULT_NETWORK_ALL = -1;
        public static final int DEFAULT_NETWORK_NO = 1;
        public static final int DEFAULT_NETWORK_YES = 2;
        public static final int METERED_ALL = -1;
        public static final int METERED_NO = 1;
        public static final int METERED_YES = 2;
        public static final int ROAMING_ALL = -1;
        public static final int ROAMING_NO = 1;
        public static final int ROAMING_YES = 2;
        public static final int STATE_ALL = -1;
        public static final int STATE_DEFAULT = 1;
        public static final int STATE_FOREGROUND = 2;
        public static final int TAG_NONE = 0;
        public static final int UID_ALL = -1;
        public static final int UID_REMOVED = -4;
        public static final int UID_TETHERING = -5;

        public Bucket() {
        }

        public int getUid() {
            return 0;
        }

        public int getTag() {
            return 0;
        }

        public int getState() {
            return 0;
        }

        public int getMetered() {
            return 0;
        }

        public int getRoaming() {
            return 0;
        }

        public int getDefaultNetworkStatus() {
            return 0;
        }

        public long getStartTimeStamp() {
            return 0L;
        }

        public long getEndTimeStamp() {
            return 0L;
        }

        public long getRxBytes() {
            return 0L;
        }

        public long getTxBytes() {
            return 0L;
        }

        public long getRxPackets() {
            return 0L;
        }

        public long getTxPackets() {
            return 0L;
        }
    }
}
