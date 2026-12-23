package android.os;

/**
 * Guest 侧 android.os.ConditionVariable，语义对齐 AOSP：open/close/block 通过
 * Java monitor 的 wait/notifyAll 实现，block(timeout) 以 elapsedRealtime 计时。
 */
public class ConditionVariable {
    private boolean mCondition;

    public ConditionVariable() {
        this(false);
    }

    public ConditionVariable(boolean state) {
        mCondition = state;
    }

    public synchronized void open() {
        mCondition = true;
        notifyAll();
    }

    public synchronized void close() {
        mCondition = false;
    }

    public synchronized void block() {
        while (!mCondition) {
            try {
                wait();
            } catch (InterruptedException e) {
                // AOSP: 被中断后继续等待条件满足
            }
        }
    }

    public synchronized boolean block(long timeout) {
        long end = SystemClock.elapsedRealtime() + timeout;
        while (!mCondition) {
            if (timeout > 0) {
                long remain = end - SystemClock.elapsedRealtime();
                if (remain <= 0) {
                    return false;
                }
                try {
                    wait(remain);
                } catch (InterruptedException e) {
                }
            } else {
                try {
                    wait();
                } catch (InterruptedException e) {
                }
            }
        }
        return true;
    }
}
