package android.os;

/** Thread with a dedicated guest Looper and message queue. */
public class HandlerThread extends Thread {
    private Looper mLooper;

    public HandlerThread(String name) {
        super(name);
    }

    public HandlerThread(String name, int priority) {
        super(name);
        setPriority(priority);
    }

    public synchronized void start() {
        if (mLooper != null) return;
        mLooper = VmLooper.prepareForThread(this);
    }

    @Override
    public void run() {
        if (mLooper == null) mLooper = VmLooper.prepareForThread(this);
        Looper.loop();
    }

    public Looper getLooper() {
        return mLooper;
    }

    public boolean quit() {
        if (mLooper == null) return false;
        mLooper.quit();
        return true;
    }

    public boolean quitSafely() {
        if (mLooper == null) return false;
        mLooper.quitSafely();
        return true;
    }
}
