package java.util.concurrent;

import java.util.ArrayList;
import java.util.Collection;
import java.util.List;

public class ThreadPoolExecutor extends AbstractExecutorService {
    private int corePoolSize;
    private int maximumPoolSize;
    private long keepAliveMillis;
    private BlockingQueue<Runnable> workQueue;
    private ThreadFactory threadFactory;
    private RejectedExecutionHandler rejectionHandler;
    private boolean allowCoreTimeout;
    private boolean shutdown;
    private int workerCount;
    private int largestPoolSize;
    private int activeCount;
    private long completedTasks;
    private long submittedTasks;
    private Worker firstWorker;

    public ThreadPoolExecutor(
            int corePoolSize,
            int maximumPoolSize,
            long keepAliveTime,
            TimeUnit unit,
            BlockingQueue<Runnable> workQueue) {
        this(
                corePoolSize,
                maximumPoolSize,
                keepAliveTime,
                unit,
                workQueue,
                null,
                null);
    }

    public ThreadPoolExecutor(
            int corePoolSize,
            int maximumPoolSize,
            long keepAliveTime,
            TimeUnit unit,
            BlockingQueue<Runnable> workQueue,
            ThreadFactory threadFactory) {
        this(
                corePoolSize,
                maximumPoolSize,
                keepAliveTime,
                unit,
                workQueue,
                threadFactory,
                null);
    }

    public ThreadPoolExecutor(
            int corePoolSize,
            int maximumPoolSize,
            long keepAliveTime,
            TimeUnit unit,
            BlockingQueue<Runnable> workQueue,
            RejectedExecutionHandler rejectionHandler) {
        this(
                corePoolSize,
                maximumPoolSize,
                keepAliveTime,
                unit,
                workQueue,
                null,
                rejectionHandler);
    }

    public ThreadPoolExecutor(
            int corePoolSize,
            int maximumPoolSize,
            long keepAliveTime,
            TimeUnit unit,
            BlockingQueue<Runnable> workQueue,
            ThreadFactory threadFactory,
            RejectedExecutionHandler rejectionHandler) {
        if (corePoolSize < 0
                || maximumPoolSize <= 0
                || maximumPoolSize < corePoolSize
                || keepAliveTime < 0
                || unit == null
                || workQueue == null) {
            throw new IllegalArgumentException("invalid executor configuration");
        }
        this.corePoolSize = corePoolSize;
        this.maximumPoolSize = maximumPoolSize;
        this.keepAliveMillis = unit.toMillis(keepAliveTime);
        this.workQueue = workQueue;
        this.threadFactory = threadFactory;
        this.rejectionHandler = rejectionHandler;
    }

    private static boolean isDbgTask(Runnable command) {
        if (command == null) return false;
        String n = command.getClass().getName();
        return n.indexOf("facebook") >= 0 || n.indexOf("fresco") >= 0
                || n.indexOf("imagepipeline") >= 0 || n.indexOf("g0.e") >= 0;
    }

    private static boolean isCloudDbg(Runnable command) {
        return false;
    }

    @Override
    public void execute(Runnable command) {
        if (command == null) {
            throw new NullPointerException("command");
        }
        if (isDbgTask(command)) {
            android.util.Log.i("NestVmTpe", "submit " + command.getClass().getName()
                    + " core=" + corePoolSize + " max=" + maximumPoolSize
                    + " wc=" + workerCount + " q=" + (workQueue == null ? -1 : workQueue.size()));
        }
        boolean rejectShutdown = false;
        int wc = 0;
        int core = 0;
        synchronized (this) {
            ensureInitialized();
            if (shutdown) {
                rejectShutdown = true;
            } else {
                submittedTasks++;
                wc = workerCount;
                core = corePoolSize;
            }
        }
        if (rejectShutdown) {
            reject(command);
            return;
        }
        // JDK 语义：以下慢操作（线程创建/start、队列 offer）都在执行器锁外执行，
        // 避免 UI 线程提交任务时与 worker 的 activeCount 锁竞争或等待线程启动。
        boolean jobDbg;
        try {
            jobDbg = workQueue instanceof PriorityBlockingQueue
                    && String.valueOf(((PriorityBlockingQueue)workQueue).comparator()).indexOf("JobThreadPool") >= 0;
        } catch (Throwable ignored) { jobDbg = false; }
        if (jobDbg) android.util.Log.i("NestVmTpeD", "execute#" + System.identityHashCode(this) + " " + command + " wc=" + wc + " core=" + core + " thread=" + Thread.currentThread().getName());
        if (wc < core) {
            if (addWorker(command, true)) {
                if (jobDbg) android.util.Log.i("NestVmTpeD", "addWorker-ok#" + System.identityHashCode(this) + " " + command);
                return;
            }
            if (jobDbg) android.util.Log.i("NestVmTpeD", "addWorker-fail#" + System.identityHashCode(this) + " " + command);
        }
        boolean offered = false;
        if (!isShutdown()) {
            offered = workQueue.offer(command);
        }
        if (offered) {
            boolean jobDbgOffer = false;
            if (workQueue instanceof PriorityBlockingQueue) {
                try {
                    jobDbgOffer = String.valueOf(((PriorityBlockingQueue)workQueue).comparator()).indexOf("JobThreadPool") >= 0;
                } catch (Throwable ignored) {}
            }
            if (jobDbgOffer) android.util.Log.i("NestVmTpeD", "offer#" + System.identityHashCode(this) + " " + command + " q=" + workQueue.size() + " wc=" + wc + " core=" + core);
            boolean needWorker = false;
            synchronized (this) {
                if (shutdown) {
                    if (workQueue.remove(command)) {
                        rejectShutdown = true;
                    }
                } else if (workerCount == 0 || workerCount < corePoolSize) {
                    needWorker = true;
                }
                notifyAll();
            }
            if (rejectShutdown) {
                reject(command);
                return;
            }
            if (needWorker) {
                addWorker(null, false);
            }
            return;
        }
        if (addWorker(command, false)) {
            return;
        }
        reject(command);
    }

    @Override
    public <T> List<Future<T>> invokeAll(
            Collection<? extends Callable<T>> tasks) throws InterruptedException {
        if (tasks == null) {
            throw new NullPointerException("tasks");
        }
        ArrayList<Future<T>> futures = new ArrayList<Future<T>>(tasks.size());
        for (Callable<T> task : tasks) {
            futures.add(submit(task));
        }
        for (Future<T> future : futures) {
            if (!future.isDone()) {
                try {
                    future.get();
                } catch (ExecutionException ignored) {
                } catch (CancellationException ignored) {
                }
            }
        }
        return futures;
    }

    @Override
    public <T> T invokeAny(
            Collection<? extends Callable<T>> tasks)
            throws InterruptedException, ExecutionException {
        List<Future<T>> futures = invokeAll(tasks);
        ExecutionException last = null;
        for (Future<T> future : futures) {
            try {
                return future.get();
            } catch (ExecutionException failure) {
                last = failure;
            }
        }
        if (last != null) {
            throw last;
        }
        throw new ExecutionException(new IllegalStateException("no task"));
    }

    @Override
    public synchronized void shutdown() {
        if (shutdown) {
            return;
        }
        shutdown = true;
        interruptWorkers();
        notifyAll();
    }

    @Override
    public synchronized List<Runnable> shutdownNow() {
        shutdown = true;
        ArrayList<Runnable> drained = new ArrayList<Runnable>();
        ensureInitialized();
        workQueue.drainTo(drained);
        interruptWorkers();
        notifyAll();
        return drained;
    }

    @Override
    public synchronized boolean isShutdown() {
        return shutdown;
    }

    @Override
    public synchronized boolean isTerminated() {
        return shutdown && workerCount == 0;
    }

    /** AOSP/OpenJDK：已 shutdown 但尚有 worker 在执行任务。 */
    public synchronized boolean isTerminating() {
        return shutdown && workerCount > 0;
    }

    @Override
    public synchronized boolean awaitTermination(long timeout, TimeUnit unit)
            throws InterruptedException {
        long remaining = unit.toNanos(timeout);
        long deadline = System.nanoTime() + remaining;
        while (!isTerminated()) {
            if (remaining <= 0) {
                return false;
            }
            TimeUnit.NANOSECONDS.timedWait(this, remaining);
            remaining = deadline - System.nanoTime();
        }
        return true;
    }

    public synchronized int getCorePoolSize() {
        return corePoolSize;
    }

    public synchronized int getMaximumPoolSize() {
        return maximumPoolSize;
    }

    public synchronized int getPoolSize() {
        return workerCount;
    }

    public synchronized int getLargestPoolSize() {
        return largestPoolSize;
    }

    public synchronized int getActiveCount() {
        return activeCount;
    }

    public synchronized long getTaskCount() {
        return submittedTasks;
    }

    public synchronized long getCompletedTaskCount() {
        return completedTasks;
    }

    public synchronized BlockingQueue<Runnable> getQueue() {
        ensureInitialized();
        return workQueue;
    }

    public synchronized boolean remove(Runnable task) {
        ensureInitialized();
        return workQueue.remove(task);
    }

    public synchronized void setCorePoolSize(int size) {
        // Android libcore 基于 JDK 8：允许先调大 core 再调大 max（JDK-7153400）。
        if (size < 0) {
            throw new IllegalArgumentException("invalid core pool size");
        }
        corePoolSize = size;
        notifyAll();
    }

    public synchronized void setMaximumPoolSize(int size) {
        if (size <= 0 || size < corePoolSize) {
            throw new IllegalArgumentException("invalid maximum pool size");
        }
        maximumPoolSize = size;
        notifyAll();
    }

    public synchronized void setKeepAliveTime(long time, TimeUnit unit) {
        if (time < 0 || unit == null) {
            throw new IllegalArgumentException("invalid keep alive time");
        }
        keepAliveMillis = unit.toMillis(time);
        notifyAll();
    }

    public synchronized long getKeepAliveTime(TimeUnit unit) {
        if (unit == null) throw new NullPointerException("unit");
        return unit.convert(keepAliveMillis, TimeUnit.MILLISECONDS);
    }

    public synchronized void setThreadFactory(ThreadFactory factory) {
        if (factory == null) throw new NullPointerException("threadFactory");
        this.threadFactory = factory;
    }

    public synchronized ThreadFactory getThreadFactory() {
        return threadFactory;
    }

    public synchronized void allowCoreThreadTimeOut(boolean value) {
        allowCoreTimeout = value;
        notifyAll();
    }

    public synchronized boolean allowsCoreThreadTimeOut() {
        return allowCoreTimeout;
    }

    public synchronized boolean prestartCoreThread() {
        if (workerCount >= corePoolSize) {
            return false;
        }
        addWorker(null, true);
        return true;
    }

    public synchronized int prestartAllCoreThreads() {
        int started = 0;
        while (workerCount < corePoolSize) {
            if (!addWorker(null, true)) break;
            started++;
        }
        return started;
    }

    public synchronized void setRejectedExecutionHandler(RejectedExecutionHandler handler) {
        if (handler == null) throw new NullPointerException();
        this.rejectionHandler = handler;
    }

    public synchronized RejectedExecutionHandler getRejectedExecutionHandler() {
        return rejectionHandler;
    }

    public void purge() {
    }

    protected void beforeExecute(Thread thread, Runnable task) {
    }

    protected void afterExecute(Runnable task, Throwable failure) {
    }

    protected void terminated() {
    }

    private void ensureInitialized() {
        if (workQueue == null) {
            int processors = Runtime.getRuntime().availableProcessors();
            corePoolSize = 0;
            maximumPoolSize = Math.max(1, processors);
            keepAliveMillis = 60_000L;
            workQueue = new LinkedBlockingQueue<Runnable>();
        }
    }

    protected Thread createWorkerThread(Runnable task) {
        return threadFactory == null ? new Thread(task) : threadFactory.newThread(task);
    }

    private boolean addWorker(Runnable firstTask, boolean core) {
        Worker worker = new Worker(firstTask);
        synchronized (this) {
            if (shutdown) {
                return false;
            }
            if (workerCount >= (core ? corePoolSize : maximumPoolSize)) {
                return false;
            }
            worker.next = firstWorker;
            firstWorker = worker;
            workerCount++;
            largestPoolSize = Math.max(largestPoolSize, workerCount);
        }
        Thread thread;
        try {
            thread = createWorkerThread(worker);
        } catch (Throwable failure) {
            synchronized (this) {
                removeWorker(worker);
            }
            return false;
        }
        if (thread == null) {
            synchronized (this) {
                removeWorker(worker);
            }
            return false;
        }
        synchronized (this) {
            worker.thread = thread;
            notifyAll();
        }
        try {
            // 不在执行器锁内启动线程：Thread.start 涉及宿主线程创建/guest 运行时
            // 挂接，持锁启动会把所有提交任务的主线程/工作线程串行阻塞。
            thread.start();
        } catch (Throwable failure) {
            synchronized (this) {
                removeWorker(worker);
            }
            return false;
        }
        return true;
    }

    private void interruptWorkers() {
        for (Worker worker = firstWorker; worker != null; worker = worker.next) {
            if (worker.thread != null) {
                worker.thread.interrupt();
            }
        }
    }

    private void removeWorker(Worker worker) {
        Worker previous = null;
        Worker current = firstWorker;
        while (current != null) {
            if (current == worker) {
                if (previous == null) {
                    firstWorker = current.next;
                } else {
                    previous.next = current.next;
                }
                current.next = null;
                workerCount--;
                notifyAll();
                return;
            }
            previous = current;
            current = current.next;
        }
    }

    private void reject(Runnable command) {
        RejectedExecutionHandler handler = rejectionHandler;
        if (handler == null) {
            handler = new AbortPolicy();
        }
        handler.rejectedExecution(command, this);
    }

    private final class Worker implements Runnable {
        Thread thread;
        Worker next;
        private Runnable firstTask;

        Worker(Runnable firstTask) {
            this.firstTask = firstTask;
        }

        @Override
        public void run() {
            try {
                Runnable task = firstTask;
                firstTask = null;
                while (true) {
                    if (task == null) {
                        boolean blockingTake = false;
                        boolean isShutdown = false;
                        synchronized (ThreadPoolExecutor.this) {
                            ensureInitialized();
                            isShutdown = shutdown;
                            if (isShutdown) {
                                task = workQueue.poll();
                            } else {
                                blockingTake = workerCount <= corePoolSize
                                        && !allowCoreTimeout;
                            }
                        }
                        if (task == null) {
                            if (isShutdown) {
                                return;
                            }
                            try {
                                task = blockingTake
                                        ? workQueue.take()
                                        : workQueue.poll(
                                                keepAliveMillis,
                                                TimeUnit.MILLISECONDS);
                            } catch (InterruptedException interruption) {
                                synchronized (ThreadPoolExecutor.this) {
                                    if (!shutdown) {
                                        Thread.currentThread().interrupt();
                                        return;
                                    }
                                }
                                continue;
                            }
                            if (task == null) {
                                synchronized (ThreadPoolExecutor.this) {
                                    if (shutdown && workQueue.isEmpty()) {
                                        return;
                                    }
                                    // JDK allowCoreThreadTimeOut 语义：开启后核心线程
                                    // 空闲超时同样退出；未开启时仅非核心线程退出。
                                    if (allowCoreTimeout || workerCount > corePoolSize) {
                                        return;
                                    }
                                    if (workerCount == 0) {
                                        return;
                                    }
                                }
                                continue;
                            }
                        }
                    }
                    synchronized (ThreadPoolExecutor.this) {
                        activeCount++;
                    }
                    boolean cloudDbg = isCloudDbg(task);
                    boolean jobThread = Thread.currentThread().getName().startsWith("JobThP");
                    if (jobThread) android.util.Log.i("NestVmTpeD", "start " + task + " wc=" + workerCount + " thread=" + Thread.currentThread().getName());
                    Throwable failure = null;
                    boolean dbgTask = isDbgTask(task);
                    try {
                        beforeExecute(thread, task);
                        task.run();
                    } catch (Throwable thrown) {
                        failure = thrown;
                        if (jobThread) android.util.Log.i("NestVmTpeD", "throw " + thrown + " task=" + task + " thread=" + Thread.currentThread().getName());
                        if (dbgTask) {
                            android.util.Log.e("NestVmTpe", "fail " + task.getClass().getName(), thrown);
                        } else {
                            android.util.Log.e("NestVmTpe", "fail(other) " + task.getClass().getName(), thrown);
                        }
                    }
                    if (dbgTask) {
                        android.util.Log.i("NestVmTpe", "done " + task.getClass().getName());
                    }
                    if (jobThread) android.util.Log.i("NestVmTpeD", "done " + task + " fail=" + failure + " thread=" + Thread.currentThread().getName());
                    synchronized (ThreadPoolExecutor.this) {
                        activeCount--;
                        completedTasks++;
                    }
                    // JDK 语义：afterExecute 在释放执行器锁之后回调。
                    afterExecute(task, failure);
                    task = null;
                }
            } finally {
                synchronized (ThreadPoolExecutor.this) {
                    removeWorker(this);
                    if (shutdown && workerCount == 0) {
                        terminated();
                    } else if (!shutdown && !workQueue.isEmpty()
                            && workerCount < Math.max(1, corePoolSize)) {
                        addWorker(null, false);
                    }
                }
            }
        }
    }

    public static class AbortPolicy implements RejectedExecutionHandler {
        @Override
        public void rejectedExecution(
                Runnable task,
                ThreadPoolExecutor executor) {
            throw new RejectedExecutionException("task rejected");
        }
    }

    public static class CallerRunsPolicy implements RejectedExecutionHandler {
        @Override
        public void rejectedExecution(
                Runnable task,
                ThreadPoolExecutor executor) {
            if (!executor.isShutdown()) {
                task.run();
            }
        }
    }

    public static class DiscardPolicy implements RejectedExecutionHandler {
        @Override
        public void rejectedExecution(
                Runnable task,
                ThreadPoolExecutor executor) {
        }
    }

    public static class DiscardOldestPolicy
            implements RejectedExecutionHandler {
        @Override
        public void rejectedExecution(
                Runnable task,
                ThreadPoolExecutor executor) {
            if (!executor.isShutdown()) {
                executor.getQueue().poll();
                executor.execute(task);
            }
        }
    }
}
