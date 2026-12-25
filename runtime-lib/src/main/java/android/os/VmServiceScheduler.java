package android.os;

/**
 * 主 Looper 上的服务生命周期派发任务。startService/bindService 在调用时
 * 记录待执行操作，随后把本 Runnable post 到主线程，由 dispatch 在下一轮
 * 消息循环里创建 Service 实例并执行 onCreate/onStartCommand/onBind。
 */
public final class VmServiceScheduler implements Runnable {
    private final long opId;

    public VmServiceScheduler(long opId) {
        this.opId = opId;
    }

    @Override
    public void run() {
        dispatch(opId);
    }

    private static native void dispatch(long opId);
}
