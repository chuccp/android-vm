package java.util.concurrent;

import java.util.List;

/** Guest-VM executor lifecycle. */
public interface ExecutorService extends Executor {
    void shutdown();

    List<Runnable> shutdownNow();

    boolean isShutdown();

    boolean isTerminated();
}
