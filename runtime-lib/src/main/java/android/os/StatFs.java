package android.os;

/**
 * Guest 侧 android.os.StatFs（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class StatFs {

    public StatFs() {
    }

    public StatFs(java.lang.String a0) {
    }

    public void restat(java.lang.String a0) {
    }

    public int getBlockSize() {
        return 0;
    }

    public long getBlockSizeLong() {
        return 0L;
    }

    public int getBlockCount() {
        return 0;
    }

    public long getBlockCountLong() {
        return 0L;
    }

    public int getFreeBlocks() {
        return 0;
    }

    public long getFreeBlocksLong() {
        return 0L;
    }

    public long getFreeBytes() {
        return 0L;
    }

    public int getAvailableBlocks() {
        return 0;
    }

    public long getAvailableBlocksLong() {
        return 0L;
    }

    public long getAvailableBytes() {
        return 0L;
    }

    public long getTotalBytes() {
        return 0L;
    }
}
