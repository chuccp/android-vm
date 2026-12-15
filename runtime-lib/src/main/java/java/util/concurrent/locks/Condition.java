package java.util.concurrent.locks;

/** Minimal Condition surface; backed by the owning lock's monitor. */
public interface Condition {
    void await();

    void signal();

    void signalAll();
}
