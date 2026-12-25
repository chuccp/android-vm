package android.os;

/** Per-thread message loop; scheduler identity is supplied by VmLooper. */
public final class Looper {
    private static Looper sMainLooper;

    final MessageQueue mQueue;
    final Thread mThread;

    private Looper() {
        this(Thread.currentThread());
    }

    private Looper(Thread thread) {
        mThread = thread;
        mQueue = new MessageQueue();
    }

    public static void prepare() {
        VmLooper.prepare(false);
    }

    public static void prepareMainLooper() {
        VmLooper.prepare(true);
    }

    public static Looper getMainLooper() {
        return VmLooper.getMainLooper();
    }

    public static Looper myLooper() {
        return VmLooper.myLooper();
    }

    public static MessageQueue myQueue() {
        Looper looper = myLooper();
        if (looper == null) {
            throw new NullPointerException("Looper.myQueue() on thread with no Looper");
        }
        return looper.mQueue;
    }

    public static void loop() {
        // 宿主消息泵（PumpQueuesRealtime*）驱动派发期间，本线程再次进入
        // Looper.loop() 时直接返回：外层泵就是本线程的消息循环，避免占用泵后
        // 永不返回（应用常把主循环包进 Runnable 做崩溃护栏）。
        if (VmLooper.isPumping()) return;
        Looper looper = myLooper();
        if (looper == null) {
            throw new RuntimeException(
                    "No Looper; Looper.prepare() wasn't called on this thread.");
        }
        MessageQueue queue = looper.mQueue;
        while (true) {
            Message message = queue.nextBlocking();
            if (message == null) return;
            Handler target = message.target;
            if (target == null) continue;
            target.dispatchMessage(message);
            message.recycleUnchecked();
        }
    }

    public void quit() {
        mQueue.quit(false);
    }

    public void quitSafely() {
        mQueue.quit(true);
    }

    public Thread getThread() {
        return mThread;
    }

    public MessageQueue getQueue() {
        return mQueue;
    }

    @Override
    public String toString() {
        return "Looper (" + mThread + ")";
    }
}
