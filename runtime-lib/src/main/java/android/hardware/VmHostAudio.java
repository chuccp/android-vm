package android.hardware;

/**
 * Guest AudioTrack -> 宿主音频输出的窄桥（宿主 AAudio 共享流）。
 *
 * <p>句柄 0 表示未创建/创建失败，调用方保留纯 guest 计时回退。
 * 采样数据按 guest 的编码/声道数传入，由宿主桥转换为 AAudio 输出格式。
 */
public final class VmHostAudio {
    private VmHostAudio() {
    }

    /** 创建宿主输出流，成功返回正整数句柄，失败返回 0。 */
    public static native int open(int sampleRate, int channelCount, int encoding,
                                  int bufferSizeInBytes);

    /** 写入 guest PCM 字节；返回实际接受的字节数，负值表示宿主流错误。 */
    public static native int write(int handle, byte[] data, int offset, int sizeInBytes,
                                   int writeMode);

    public static native void play(int handle);

    public static native void pause(int handle);

    public static native void stop(int handle);

    public static native void flush(int handle);

    public static native void release(int handle);

    public static native void setVolume(int handle, float gain);
}