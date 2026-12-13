package java.io;

/**
 * Guest 侧 java.io.Closeable（lib owner）。
 *
 * <p>ParcelFileDescriptor 等资源类实现它；缺这个接口会让实现类在定义阶段
 * 因 "interface not found" 失败、随后表现为 "class not found"。
 */
public interface Closeable extends AutoCloseable {

    @Override
    void close() throws IOException;
}
