package twtest;

import java.util.concurrent.locks.LockSupport;

/**
 * Thread state owned by Guest Java: group, priority, daemon, context loader,
 * ThreadLocal inheritance, ThreadLocalRandom and termination.
 */
public class ThreadJavaStateProbe {
    private static String check(boolean condition, String name) {
        return name + (condition ? ": OK\n" : ": FAIL\n");
    }

    public static String run() {
        StringBuilder out = new StringBuilder();
        ThreadGroup group = new ThreadGroup("state-group");
        group.setMaxPriority(7);

        final InheritableThreadLocal<String> inherited =
                new InheritableThreadLocal<String>();
        final ThreadLocal<String> local = new ThreadLocal<String>();
        final InheritableThreadLocal<String>[] many =
                new InheritableThreadLocal[32];
        for (int i = 0; i < many.length; i++) {
            many[i] = new InheritableThreadLocal<String>();
            many[i].set("value-" + i);
        }
        inherited.set("parent");
        local.set("parent-only");
        final Thread parent = Thread.currentThread();
        parent.setContextClassLoader(ThreadJavaStateProbe.class.getClassLoader());

        final boolean[] sawInherited = new boolean[1];
        final boolean[] isolatedLocal = new boolean[1];
        final boolean[] inheritedLoader = new boolean[1];
        final boolean[] inheritedCollisions = new boolean[1];
        Thread worker = new Thread(group, new Runnable() {
            public void run() {
                sawInherited[0] = "parent".equals(inherited.get());
                isolatedLocal[0] = local.get() == null;
                inheritedLoader[0] = Thread.currentThread().getContextClassLoader()
                        == parent.getContextClassLoader();
                boolean valuesMatch = true;
                for (int i = 0; i < many.length; i++) {
                    if (!("value-" + i).equals(many[i].get())) {
                        valuesMatch = false;
                        break;
                    }
                }
                inheritedCollisions[0] = valuesMatch;
                try {
                    Thread.sleep(100L);
                } catch (InterruptedException ignored) {
                }
            }
        }, "state-worker");
        worker.setPriority(8);
        worker.setDaemon(true);

        out.append(check(worker.getState() == Thread.State.NEW,
                "thread-java-new"));
        out.append(check(worker.getThreadGroup() == group, "thread-java-group"));
        out.append(check(worker.getPriority() == 7, "thread-java-priority-clamp"));
        out.append(check(worker.isDaemon(), "thread-java-daemon"));
        out.append(check(worker.getName().equals("state-worker"), "thread-java-name"));
        ThreadGroup destroyed = new ThreadGroup(group, "destroyed");
        destroyed.destroy();
        boolean destroyedAccessAllowed;
        try {
            destroyed.checkAccess();
            destroyedAccessAllowed = true;
        } catch (IllegalThreadStateException unexpected) {
            destroyedAccessAllowed = false;
        }
        out.append(check(destroyedAccessAllowed,
                "thread-java-destroyed-check-access"));
        out.append(check(!worker.isVirtual(), "thread-java-platform-not-virtual"));

        boolean joined = false;
        boolean stackSnapshotValid = false;
        boolean workerStackSnapshotValid = false;
        try {
            worker.start();
            Thread.sleep(20L);
            StackTraceElement[] currentTrace = Thread.currentThread().getStackTrace();
            stackSnapshotValid = currentTrace != null && currentTrace.length > 0;
            StackTraceElement[] workerTrace = worker.getStackTrace();
            workerStackSnapshotValid = workerTrace != null && workerTrace.length > 0;
            out.append(check(worker.isAlive(), "thread-java-alive"));
            out.append(check(group.activeCount() >= 1, "thread-java-group-active"));
            out.append(check(worker.getState() != Thread.State.NEW
                    && worker.getState() != Thread.State.TERMINATED,
                    "thread-java-running-state"));
            worker.join(3000L);
            joined = !worker.isAlive();
        } catch (Throwable error) {
            out.append("thread-java-lifecycle: FAIL ").append(error).append('\n');
        }

        out.append(check(stackSnapshotValid, "thread-java-stack-snapshot"));
        out.append(check(workerStackSnapshotValid,
                "thread-java-worker-stack-snapshot"));
        out.append(check(joined, "thread-java-join-duration"));
        out.append(check(!worker.isAlive(), "thread-java-terminated"));
        out.append(check(worker.getState() == Thread.State.TERMINATED,
                "thread-java-terminated-state"));
        out.append(check(sawInherited[0], "thread-java-inheritable-local"));
        out.append(check(isolatedLocal[0], "thread-java-local-isolated"));
        local.remove();
        out.append(check(local.get() == null, "thread-java-local-remove"));
        out.append(check(inheritedLoader[0], "thread-java-context-loader"));
        out.append(check(inheritedCollisions[0],
                "thread-java-inherited-collisions"));
        Object lock = new Object();
        boolean holdsLock;
        synchronized (lock) {
            holdsLock = Thread.holdsLock(lock);
        }
        out.append(check(holdsLock, "thread-java-holds-lock"));
        out.append(check(!Thread.holdsLock(lock), "thread-java-releases-lock"));

        Object blocker = new Object();
        LockSupport.setCurrentBlocker(blocker);
        out.append(check(LockSupport.getBlocker(Thread.currentThread()) == blocker,
                "thread-java-park-blocker"));
        LockSupport.setCurrentBlocker(null);

        boolean virtualRejected;
        try {
            Thread.startVirtualThread(new Runnable() {
                public void run() {
                }
            });
            virtualRejected = false;
        } catch (UnsupportedOperationException expected) {
            virtualRejected = true;
        }
        out.append(check(virtualRejected, "thread-java-virtual-unsupported"));

        boolean sleepZeroInterrupted = false;
        Thread.currentThread().interrupt();
        try {
            Thread.sleep(0L);
        } catch (InterruptedException expected) {
            sleepZeroInterrupted = true;
        }
        out.append(check(sleepZeroInterrupted, "thread-java-sleep-zero-interrupt"));
        out.append(check(!Thread.interrupted(), "thread-java-interrupt-cleared"));
        return out.toString();
    }
}
