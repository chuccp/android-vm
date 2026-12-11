package java.util.concurrent;

/** Creates Guest threads for executors and task pools. */
public interface ThreadFactory {
    Thread newThread(Runnable runnable);
}
