package android.os;

import java.io.File;

/**
 * Guest 侧 android.os.StatFs；容量查询转发到宿主文件系统 statvfs。
 */
public class StatFs {
    private static final long BLOCK_SIZE = 4096L;

    private File file;

    public StatFs() {
    }

    public StatFs(String path) {
        this.file = path == null ? null : new File(path);
    }

    public void restat(String path) {
        this.file = path == null ? null : new File(path);
    }

    private long usableBytes() {
        return file == null ? 0L : Math.max(0L, file.getUsableSpace());
    }

    public int getBlockSize() {
        return (int) BLOCK_SIZE;
    }

    public long getBlockSizeLong() {
        return BLOCK_SIZE;
    }

    public int getBlockCount() {
        return clampInt(getBlockCountLong());
    }

    public long getBlockCountLong() {
        return totalBytes() / BLOCK_SIZE;
    }

    public int getFreeBlocks() {
        return clampInt(getFreeBlocksLong());
    }

    public long getFreeBlocksLong() {
        return freeBytes() / BLOCK_SIZE;
    }

    public long getFreeBytes() {
        return freeBytes();
    }

    public int getAvailableBlocks() {
        return clampInt(getAvailableBlocksLong());
    }

    public long getAvailableBlocksLong() {
        return usableBytes() / BLOCK_SIZE;
    }

    public long getAvailableBytes() {
        return usableBytes();
    }

    public long getTotalBytes() {
        return totalBytes();
    }

    private long totalBytes() {
        return file == null ? 0L : Math.max(0L, file.getTotalSpace());
    }

    private long freeBytes() {
        return file == null ? 0L : Math.max(0L, file.getFreeSpace());
    }

    private static int clampInt(long value) {
        return value > Integer.MAX_VALUE ? Integer.MAX_VALUE : (int) Math.max(0L, value);
    }
}
