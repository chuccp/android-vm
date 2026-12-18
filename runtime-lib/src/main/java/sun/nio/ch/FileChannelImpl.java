package sun.nio.ch;

import java.io.FileDescriptor;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.channels.FileChannel;

// 生成补源（sun-compat）：sun.nio.ch.FileChannelImpl。
// FileInputStream/FileOutputStream.getChannel() 通过这里返回可用的
// FileChannel；Room / 广告下载等组件会直接对 channel 做 read/write/lock。
public class FileChannelImpl {
    public static FileChannel open(FileDescriptor fd, String path, boolean readable,
                                   boolean writable, Object parent) {
        return open(fd, path, readable, writable, false, parent);
    }

    public static FileChannel open(FileDescriptor fd, boolean readable, boolean writable,
                                   Object parent) {
        return open(fd, null, readable, writable, false, parent);
    }

    public static FileChannel open(FileDescriptor fd, String path, boolean readable,
                                   boolean writable, boolean sync, Object parent) {
        if (path == null) {
            // 无路径的 fd（管道/标准流等）无法用 RandomAccessFile 重开，
            // 返回空 channel，避免 getChannel() 直接崩溃。
            return new FileChannel();
        }
        try {
            String mode = readable && !writable ? "r" : "rw";
            return new FileChannel(new RandomAccessFile(path, mode));
        } catch (IOException e) {
            throw new RuntimeException(e);
        }
    }

    public void setUninterruptible() {
    }
}
