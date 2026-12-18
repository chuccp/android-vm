package android.hardware;

/**
 * Guest 侧 android.hardware.SensorDirectChannel（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class SensorDirectChannel implements java.nio.channels.Channel {

    public static final int RATE_FAST = 2;
    public static final int RATE_NORMAL = 1;
    public static final int RATE_STOP = 0;
    public static final int RATE_VERY_FAST = 3;
    public static final int TYPE_HARDWARE_BUFFER = 2;
    public static final int TYPE_MEMORY_FILE = 1;

    public SensorDirectChannel() {
    }

    public boolean isOpen() {
        return false;
    }

    public void close() {
    }

    public int configure(android.hardware.Sensor a0, int a1) {
        return 0;
    }

    public void finalize() {
    }
}
