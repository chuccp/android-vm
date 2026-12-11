package java.lang;

/**
 * Guest Java exception historically used by {@link Thread#stop()}.
 *
 * <p>The VM does not support asynchronous Java thread death. The class remains
 * available for source and binary compatibility with code that catches it.
 */
public class ThreadDeath extends Error {
    public ThreadDeath() {
    }
}
