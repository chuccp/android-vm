package java.util.concurrent;

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.atomic.AtomicInteger;

/** Guest-VM executor factories backed by VM threads and monitors. */
public final class Executors {
    private static final AtomicInteger POOL_NUMBER = new AtomicInteger();
    private static final AtomicInteger THREAD_NUMBER = new AtomicInteger();

    private Executors() {
    }

    public static ExecutorService newFixedThreadPool(
            int threadCount, ThreadFactory threadFactory) {
        if (threadCount <= 0) {
            throw new IllegalArgumentException("thread count must be positive");
        }
        if (threadFactory == null) throw new NullPointerException("threadFactory");
        return new FixedThreadPool(threadCount, threadFactory);
    }

    public static ExecutorService newFixedThreadPool(int threadCount) {
        return newFixedThreadPool(threadCount, defaultThreadFactory());
    }

    public static ExecutorService newSingleThreadExecutor() {
        return newFixedThreadPool(1);
    }

    public static ExecutorService newSingleThreadExecutor(ThreadFactory factory) {
        return newFixedThreadPool(1, factory);
    }

    public static ThreadFactory defaultThreadFactory() {
        return new DefaultThreadFactory();
    }

    private static final class DefaultThreadFactory implements ThreadFactory {
        private final int poolNumber = POOL_NUMBER.incrementAndGet();

        @Override
        public Thread newThread(Runnable runnable) {
            Thread thread = new Thread(
                    runnable, "pool-" + poolNumber + "-thread-"
                    + THREAD_NUMBER.incrementAndGet());
            thread.setDaemon(false);
            return thread;
        }
    }

    private static final class FixedThreadPool implements ExecutorService {
        private static final Runnable[] EMPTY = new Runnable[0];

        private final Object lock = new Object();
        private Runnable[] tasks = EMPTY;
        private int head;
        private int activeWorkers;
        private boolean shutdown;

        FixedThreadPool(int threadCount, ThreadFactory factory) {
            Worker worker = new Worker();
            for (int index = 0; index < threadCount; index++) {
                Thread thread = factory.newThread(worker);
                if (thread == null) {
                    throw new NullPointerException("ThreadFactory produced null");
                }
                activeWorkers++;
                thread.start();
            }
        }

        @Override
        public void execute(Runnable command) {
            if (command == null) throw new NullPointerException("command");
            synchronized (lock) {
                if (shutdown) {
                    throw new RejectedExecutionException("executor is shut down");
                }
                append(command);
                lock.notify();
            }
        }

        private void append(Runnable command) {
            int pending = tasks.length - head;
            if (head != 0 && pending + 1 < tasks.length) {
                if (head > 0) {
                    System.arraycopy(tasks, head, tasks, 0, pending);
                    head = 0;
                }
            }
            if (head + pending == tasks.length) {
                int capacity = tasks.length == 0 ? 8 : tasks.length * 2;
                Runnable[] grown = new Runnable[capacity];
                System.arraycopy(tasks, head, grown, 0, pending);
                tasks = grown;
                head = 0;
            }
            tasks[head + pending] = command;
        }

        private Runnable take() throws InterruptedException {
            synchronized (lock) {
                while (!shutdown && head == tasks.length) lock.wait();
                if (head == tasks.length) return null;
                Runnable task = tasks[head];
                tasks[head++] = null;
                if (head == tasks.length) {
                    tasks = EMPTY;
                    head = 0;
                }
                return task;
            }
        }

        @Override
        public void shutdown() {
            synchronized (lock) {
                shutdown = true;
                lock.notifyAll();
            }
        }

        @Override
        public List<Runnable> shutdownNow() {
            ArrayList<Runnable> pending = new ArrayList<Runnable>();
            synchronized (lock) {
                shutdown = true;
                while (head < tasks.length) pending.add(tasks[head++]);
                tasks = EMPTY;
                head = 0;
                lock.notifyAll();
            }
            return pending;
        }

        @Override
        public boolean isShutdown() {
            synchronized (lock) {
                return shutdown;
            }
        }

        @Override
        public boolean isTerminated() {
            synchronized (lock) {
                return shutdown && activeWorkers == 0;
            }
        }

        private final class Worker implements Runnable {
            @Override
            public void run() {
                try {
                    while (true) {
                        Runnable task = take();
                        if (task == null) return;
                        try {
                            task.run();
                        } catch (Throwable ignored) {
                            // Executors replace failed workers; the pool remains live.
                        }
                    }
                } catch (InterruptedException interrupted) {
                    Thread.currentThread().interrupt();
                } finally {
                    synchronized (lock) {
                        activeWorkers--;
                        lock.notifyAll();
                    }
                }
            }
        }
    }
}
