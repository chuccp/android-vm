package android.os;

/**
 * 宿主 MediaCodec 异步回调泵事件（framework/intrinsics/framework_media_codec.cc 绑定
 * run()）。kind=0 为周期轮询宿主编解码器并发起 MediaCodec.Callback 回调。
 */
public final class VmHostCodecEvent implements Runnable {
    public Object codec;
    public int kind;
    public int index;
    public int offset;
    public int size;
    public int flags;
    public long presentationTimeUs;

    public VmHostCodecEvent() {
    }

    @Override
    public void run() {
    }
}