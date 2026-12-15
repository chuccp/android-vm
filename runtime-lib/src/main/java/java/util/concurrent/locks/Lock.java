package java.util.concurrent.locks;

/** Minimal guest-side Lock API used by AndroidX and Kotlin helpers. */
public interface Lock {
    void lock();

    void unlock();

    boolean tryLock();

    Condition newCondition();
}
