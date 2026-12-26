package android.os;

/**
 * Thread with a dedicated message loop.
 *
 * <p>Thread state, Looper ownership and lifecycle semantics live here. The VM
 * only supplies GuestTask scheduling, monitor wait/wake and the message queue
 * implementation used by Looper.
 */
public class HandlerThread extends Thread {
    private Looper mLooper;
    private int mPriority;
    private int mTid = -1;

    public HandlerThread(String name) {
        super(name);
        android.util.Log.e("NestVmHT", "ctor " + name);
        mPriority = NORM_PRIORITY;
    }

    public HandlerThread(String name, int priority) {
        super(name);
        android.util.Log.e("NestVmHT", "ctor2 " + name + " prio=" + priority);
        mPriority = priority;
    }

    protected void onLooperPrepared() {
    }

    public Looper getLooper() {
        if (!isAlive()) { android.util.Log.e("NestVmHT", "getLooper notAlive name=" + getName()); return null; }

        synchronized (this) {
            while (isAlive() && mLooper == null) {
                try {
                    wait();
                } catch (InterruptedException ignored) {
                }
            }
            android.util.Log.e("NestVmHT", "getLooper name=" + getName() + " looper=" + mLooper);
            return mLooper;
        }
    }

    public int getThreadId() {
        return mTid;
    }

    public boolean quit() {
        Looper looper = getLooper();
        if (looper == null) return false;
        looper.quit();
        return true;
    }

    public boolean quitSafely() {
        Looper looper = getLooper();
        if (looper == null) return false;
        looper.quitSafely();
        return true;
    }

    @Override
    public void run() {
        mTid = (int) getId();
        android.util.Log.e("NestVmHT", "run start " + getName());
        Looper.prepare();
        synchronized (this) {
            mLooper = Looper.myLooper();
            notifyAll();
        }
        android.util.Log.e("NestVmHT", "run prepared " + getName());
        onLooperPrepared();
        Looper.loop();
        android.util.Log.e("NestVmHT", "run loop exit " + getName());
        mTid = -1;
    }
}
