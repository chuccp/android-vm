package android.net;

/**
 * Guest 侧 android.net.TrafficStats（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class TrafficStats {

    public static final int UNSUPPORTED = -1;

    public TrafficStats() {
    }

    public static void setThreadStatsTag(int a0) {
    }

    public static int getAndSetThreadStatsTag(int a0) {
        return 0;
    }

    public static int getThreadStatsTag() {
        return 0;
    }

    public static void clearThreadStatsTag() {
    }

    public static void setThreadStatsUid(int a0) {
    }

    public static int getThreadStatsUid() {
        return 0;
    }

    public static void clearThreadStatsUid() {
    }

    public static void tagSocket(java.net.Socket a0) {
    }

    public static void untagSocket(java.net.Socket a0) {
    }

    public static void tagDatagramSocket(java.net.DatagramSocket a0) {
    }

    public static void untagDatagramSocket(java.net.DatagramSocket a0) {
    }

    public static void tagFileDescriptor(java.io.FileDescriptor a0) {
    }

    public static void untagFileDescriptor(java.io.FileDescriptor a0) {
    }

    public static void incrementOperationCount(int a0) {
    }

    public static void incrementOperationCount(int a0, int a1) {
    }

    public static long getMobileTxPackets() {
        return 0L;
    }

    public static long getMobileRxPackets() {
        return 0L;
    }

    public static long getMobileTxBytes() {
        return 0L;
    }

    public static long getMobileRxBytes() {
        return 0L;
    }

    public static long getTxPackets(java.lang.String a0) {
        return 0L;
    }

    public static long getRxPackets(java.lang.String a0) {
        return 0L;
    }

    public static long getTxBytes(java.lang.String a0) {
        return 0L;
    }

    public static long getRxBytes(java.lang.String a0) {
        return 0L;
    }

    public static long getTotalTxPackets() {
        return 0L;
    }

    public static long getTotalRxPackets() {
        return 0L;
    }

    public static long getTotalTxBytes() {
        return 0L;
    }

    public static long getTotalRxBytes() {
        return 0L;
    }

    public static long getUidTxBytes(int a0) {
        return 0L;
    }

    public static long getUidRxBytes(int a0) {
        return 0L;
    }

    public static long getUidTxPackets(int a0) {
        return 0L;
    }

    public static long getUidRxPackets(int a0) {
        return 0L;
    }

    public static long getUidTcpTxBytes(int a0) {
        return 0L;
    }

    public static long getUidTcpRxBytes(int a0) {
        return 0L;
    }

    public static long getUidUdpTxBytes(int a0) {
        return 0L;
    }

    public static long getUidUdpRxBytes(int a0) {
        return 0L;
    }

    public static long getUidTcpTxSegments(int a0) {
        return 0L;
    }

    public static long getUidTcpRxSegments(int a0) {
        return 0L;
    }

    public static long getUidUdpTxPackets(int a0) {
        return 0L;
    }

    public static long getUidUdpRxPackets(int a0) {
        return 0L;
    }
}
