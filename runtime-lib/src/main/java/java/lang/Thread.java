package java.lang;

import java.time.Duration;
import java.security.AccessControlContext;
import java.util.Collections;
import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.TimeUnit;

import sun.nio.ch.Interruptible;

public class Thread implements Runnable {
    public static final int MIN_PRIORITY = 1;
    public static final int NORM_PRIORITY = 5;
    public static final int MAX_PRIORITY = 10;

    public enum State {
        NEW,
        RUNNABLE,
        BLOCKED,
        WAITING,
        TIMED_WAITING,
        TERMINATED
    }

    public interface UncaughtExceptionHandler {
        void uncaughtException(Thread thread, Throwable throwable);
    }

    private static Thread[] allThreads = new Thread[0];
    // AOSP RuntimeInit 会安装默认未捕获异常处理器；缺省为 null 时，Sentry 等
    // 包装默认处理器的 SDK 会在收到未捕获异常时对 null 解引用而丢失真实崩溃。
    private static volatile UncaughtExceptionHandler defaultUncaughtExceptionHandler =
            new UncaughtExceptionHandler() {
                @Override
                public void uncaughtException(Thread thread, Throwable throwable) {
                    String name = thread != null ? thread.getName() : "null";
                    android.util.Log.e("AndroidRuntime", "FATAL EXCEPTION: " + name, throwable);
                }
            };
    private static long threadInitNumber;

    private String name;
    private int priority = NORM_PRIORITY;
    private ThreadGroup group;
    private Runnable target;
    private long tid;
    private int daemon;
    ThreadLocal.ThreadLocalMap threadLocals;
    ThreadLocal.ThreadLocalMap inheritableThreadLocals;
    private Object parkBlocker;
    private int threadLocalRandomSecondarySeed;
    private long threadLocalRandomSeed;
    private int threadLocalRandomProbe;
    private Object inheritedAccessControlContext;
    private UncaughtExceptionHandler uncaughtExceptionHandler;
    private volatile boolean started;
    private ClassLoader contextClassLoader;
    private Interruptible blocker;
    private final Object blockerLock = new Object();

    public Thread() {
        this(null, null, null, 0);
    }

    public Thread(Runnable target) {
        this(null, target, null, 0);
    }

    Thread(Runnable target, AccessControlContext acc) {
        this(null, target, null, 0);
        this.inheritedAccessControlContext = acc;
    }

    public Thread(String name) {
        this(null, null, name, 0);
    }

    public Thread(ThreadGroup group, Runnable target) {
        this(group, target, null, 0);
    }

    public Thread(ThreadGroup group, String name) {
        this(group, null, name, 0);
    }

    public Thread(Runnable target, String name) {
        this(null, target, name, 0);
    }

    public Thread(ThreadGroup group, Runnable target, String name) {
        this(group, target, name, 0);
    }

    public Thread(ThreadGroup group, Runnable target, String name, long stackSize) {
        this(group, target, name, stackSize, true);
    }

    public Thread(ThreadGroup group, Runnable target, String name, long stackSize,
                  boolean inheritThreadLocals) {
        Thread parent = VmThread.currentThread();
        this.group = group != null
                ? group
                : (parent != null ? parent.getThreadGroup() : ThreadGroup.getSystemGroup());
        this.target = target;
        this.name = name != null ? name : nextThreadName();
        this.daemon = parent != null && parent.daemon != 0 ? 1 : 0;
        int inheritedPriority = parent != null ? parent.getPriority() : NORM_PRIORITY;
        this.priority = min(inheritedPriority, this.group.getMaxPriority());
  if (parent != null && inheritThreadLocals
  && parent.inheritableThreadLocals != null) {
  this.inheritableThreadLocals =
  ThreadLocal.createInheritedMap(parent.inheritableThreadLocals);
  }
  if (parent != null) {
  this.contextClassLoader = parent.getContextClassLoader();
  }
        this.group.addUnstarted(this);
        try {
            registerThread(this);
            this.tid = VmThread.initialize(this, this.daemon != 0);
        } catch (Throwable failure) {
            unregisterThread(this);
            this.group.remove(this);
            throw failure;
        }
    }

    private Thread(boolean mainThread) {
        this.group = ThreadGroup.getSystemGroup();
        this.name = "main";
        this.daemon = 0;
        this.started = mainThread;
        this.tid = VmThread.initializeMain(this);
        this.contextClassLoader = ClassLoader.getSystemClassLoader();
        registerThread(this);
    }

    public static Thread startVirtualThread(Runnable task) {
        if (task == null) throw new NullPointerException("task");
        throw new UnsupportedOperationException("Virtual threads are not supported");
    }

    static Thread vmCreateMainThread() {
        return new Thread(true);
    }

    // 原生线程首次回调 Java（JNI AttachCurrentThread / native->Java 回调）时
    // 由 VM 建立独立的 Thread peer，避免共享主线程的 Thread 对象与 ThreadLocal。
    private Thread(String name, long tid, boolean attachedNative) {
        this.group = ThreadGroup.getSystemGroup();
        this.name = name != null ? name : nextThreadName();
        this.tid = tid;
        this.priority = NORM_PRIORITY;
        this.started = true;
        this.daemon = attachedNative ? 1 : 0;
        this.contextClassLoader = ClassLoader.getSystemClassLoader();
        registerThread(this);
    }

    static Thread vmCreateAttachedThread(String name, long tid) {
        return new Thread(name, tid, true);
    }

    private static synchronized void registerThread(Thread thread) {
        Thread[] current = allThreads;
        Thread[] next = new Thread[current.length + 1];
        System.arraycopy(current, 0, next, 0, current.length);
        next[current.length] = thread;
        allThreads = next;
    }

    private static synchronized void unregisterThread(Thread thread) {
        Thread[] current = allThreads;
        int matches = 0;
        for (Thread candidate : current) {
            if (candidate == thread) matches++;
        }
        if (matches == 0) return;
        Thread[] next = new Thread[current.length - matches];
        int out = 0;
        for (Thread candidate : current) {
            if (candidate != thread) next[out++] = candidate;
        }
        allThreads = next;
    }

    static synchronized Thread[] snapshotThreads() {
        Thread[] current = allThreads;
        Thread[] copy = new Thread[current.length];
        System.arraycopy(current, 0, copy, 0, current.length);
        return copy;
    }

    static synchronized void vmResetThreads() {
        allThreads = new Thread[0];
    }

    private static synchronized String nextThreadName() {
        return "Thread-" + (++threadInitNumber);
    }

    private static int min(int left, int right) {
        return left < right ? left : right;
    }

    public static Thread currentThread() {
        return VmThread.currentThread();
    }

    static void blockedOn(Interruptible b) {
        Thread me = currentThread();
        synchronized (me.blockerLock) {
            me.blocker = b;
        }
    }

    public synchronized void start() {
        if (started) throw new IllegalThreadStateException("already started");
        started = true;
        try {
            if (VmThread.start(this)) return;
        } catch (Throwable failure) {
            started = false;
            throw failure;
        }
        started = false;
        throw new IllegalThreadStateException("unable to start thread");
    }

    @Override
    public void run() {
        Runnable task = target;
        if (task != null) task.run();
    }

    public final void join() throws InterruptedException {
        VmThread.join(this, 0, 0);
    }

    public final void join(long millis) throws InterruptedException {
        join(millis, 0);
    }

    public final synchronized void join(long millis, int nanos)
            throws InterruptedException {
        if (millis < 0 || nanos < 0 || nanos > 999999) {
            throw new IllegalArgumentException("invalid join timeout");
        }
        VmThread.join(this, millis, nanos);
    }

    public final boolean join(Duration duration) throws InterruptedException {
        long nanos = TimeUnit.NANOSECONDS.convert(duration);
        State state = getState();
        if (state == State.NEW) {
            throw new IllegalThreadStateException("Thread not started");
        }
        if (state == State.TERMINATED) return true;
        if (nanos <= 0L) return false;
        long millis = nanos / 1000000L;
        int nanoPart = (int) (nanos % 1000000L);
        join(millis, nanoPart);
        return !isAlive();
    }

    public void interrupt() {
        if (!started) return;
        VmThread.interrupt(this);
    }

    public boolean isInterrupted() {
        return VmThread.isInterrupted(this, false);
    }

    public static boolean interrupted() {
        Thread current = currentThread();
        return current != null && VmThread.isInterrupted(current, true);
    }

    public static void sleep(long millis) throws InterruptedException {
        sleep(millis, 0);
    }

    public static void sleep(long millis, int nanos) throws InterruptedException {
        if (millis < 0 || nanos < 0 || nanos > 999999) {
            throw new IllegalArgumentException("invalid sleep timeout");
        }
        VmThread.sleep(millis, nanos);
    }

    public static void sleep(Duration duration) throws InterruptedException {
        long nanos = TimeUnit.NANOSECONDS.convert(duration);
        if (nanos < 0L) return;
        sleep(nanos / 1000000L, (int) (nanos % 1000000L));
    }

    public static void yield() {
        VmThread.yield();
    }

    public static void onSpinWait() {
        VmThread.onSpinWait();
    }

    public final String getName() {
        return name;
    }

    public final synchronized void setName(String name) {
        if (name == null) throw new NullPointerException("name");
        this.name = name;
    }

    public long getId() {
        return tid;
    }

    public long threadId() {
        return getId();
    }

    public static int activeCount() {
        Thread thread = currentThread();
        ThreadGroup group = thread != null ? thread.getThreadGroup() : null;
        return group != null ? group.activeCount() : 0;
    }

    public static int enumerate(Thread[] threads) {
        Thread thread = currentThread();
        ThreadGroup group = thread != null ? thread.getThreadGroup() : null;
        return group != null ? group.enumerate(threads) : 0;
    }

    public final int getPriority() {
        return priority;
    }

    public final void setPriority(int newPriority) {
        if (newPriority < MIN_PRIORITY || newPriority > MAX_PRIORITY) {
            throw new IllegalArgumentException("priority out of range");
        }
        if (group != null) {
            newPriority = min(newPriority, group.getMaxPriority());
        }
        priority = newPriority;
        VmThread.setPriority(this, newPriority);
    }

    public final boolean isDaemon() {
        return daemon != 0;
    }

    public final void setDaemon(boolean on) {
        if (started) throw new IllegalThreadStateException("already started");
        VmThread.setDaemon(this, on);
        daemon = on ? 1 : 0;
    }

    public final boolean isAlive() {
        return VmThread.isAlive(this);
    }

    public State getState() {
        switch (VmThread.getState(this, started)) {
            case 0: return State.NEW;
            case 2: return State.BLOCKED;
            case 3: return State.WAITING;
            case 4: return State.TIMED_WAITING;
            case 5: return State.TERMINATED;
            default: return State.RUNNABLE;
        }
    }

    public final boolean isVirtual() {
        return false;
    }

    public final ThreadGroup getThreadGroup() {
        if (group == null) group = ThreadGroup.getSystemGroup();
        return group;
    }

    public StackTraceElement[] getStackTrace() {
        return VmThread.getStackTrace(this);
    }

    public static Map<Thread, StackTraceElement[]> getAllStackTraces() {
        Thread[] threads = snapshotThreads();
        if (threads == null || threads.length == 0) {
            return Collections.emptyMap();
        }
        Map<Thread, StackTraceElement[]> result =
                new HashMap<Thread, StackTraceElement[]>();
        for (Thread thread : threads) {
            if (thread != null && thread.isAlive()) {
                result.put(thread, thread.getStackTrace());
            }
        }
        return result;
    }

    public static boolean holdsLock(Object object) {
        if (object == null) throw new NullPointerException("object");
        return VmMonitor.holdsLock(object);
    }

    public static void dumpStack() {
        new Exception("Stack trace").printStackTrace();
    }

    @Deprecated
    public int countStackFrames() {
        return getStackTrace().length;
    }

    public final void checkAccess() {
        // This VM has no SecurityManager layer.
    }

    public synchronized void setContextClassLoader(ClassLoader cl) {
        contextClassLoader = cl;
    }

    public synchronized ClassLoader getContextClassLoader() {
        ClassLoader loader = contextClassLoader;
        if (loader == null) {
            loader = ClassLoader.getSystemClassLoader();
            contextClassLoader = loader;
        }
        return loader;
    }

    public UncaughtExceptionHandler getUncaughtExceptionHandler() {
        UncaughtExceptionHandler handler = uncaughtExceptionHandler;
        if (handler != null) return handler;
        ThreadGroup threadGroup = getThreadGroup();
        if (threadGroup != null) return threadGroup;
        return defaultUncaughtExceptionHandler;
    }

    public void setUncaughtExceptionHandler(UncaughtExceptionHandler handler) {
        uncaughtExceptionHandler = handler;
    }

    public static void setDefaultUncaughtExceptionHandler(
            UncaughtExceptionHandler handler) {
        defaultUncaughtExceptionHandler = handler;
    }

    public static UncaughtExceptionHandler getDefaultUncaughtExceptionHandler() {
        return defaultUncaughtExceptionHandler;
    }

    final void dispatchUncaughtException(Throwable throwable) {
        UncaughtExceptionHandler handler = getUncaughtExceptionHandler();
        if (handler != defaultUncaughtExceptionHandler) {
            // 应用常整体替换默认处理器（xcrash / Sentry 等），其自身落盘在 guest 内未必可读；
            // 这里无条件补记一次，保证宿主侧始终能看到真实崩溃栈。
            try {
                android.util.Log.e("AndroidRuntime",
                        "FATAL EXCEPTION: " + (getName() != null ? getName() : "null"),
                        throwable);
            } catch (Throwable ignored) {
            }
        }
        if (handler != null) {
            handler.uncaughtException(this, throwable);
        }
    }

    @Override
    public String toString() {
        ThreadGroup g = getThreadGroup();
        return "Thread[" + getName() + "," + getPriority() + "," +
                (g == null ? "" : g.getName()) + "]";
    }

    final void vmTerminated() {
        unregisterThread(this);
        ThreadGroup currentGroup = group;
        if (currentGroup != null) currentGroup.remove(this);
        target = null;
        threadLocals = null;
        inheritableThreadLocals = null;
        parkBlocker = null;
        VmThread.release(this);
    }

    public final long vmGetRandomSeed() {
        return threadLocalRandomSeed;
    }

    public final void vmSetRandomSeed(long seed) {
        threadLocalRandomSeed = seed;
    }

    public final int vmGetRandomSecondarySeed() {
        return threadLocalRandomSecondarySeed;
    }

    public final void vmSetRandomSecondarySeed(int seed) {
        threadLocalRandomSecondarySeed = seed;
    }

    public final int vmGetRandomProbe() {
        return threadLocalRandomProbe;
    }

    public final void vmSetRandomProbe(int probe) {
        threadLocalRandomProbe = probe;
    }

    public final Object vmGetParkBlocker() {
        return parkBlocker;
    }

    public final void vmSetParkBlocker(Object blocker) {
        parkBlocker = blocker;
    }

    @Deprecated
    public final void stop() {
        throw new UnsupportedOperationException("Thread.stop");
    }

    @Deprecated
    public final synchronized void stop(Throwable throwable) {
        throw new UnsupportedOperationException("Thread.stop");
    }

    @Deprecated
    public final void destroy() {
        throw new UnsupportedOperationException("Thread.destroy");
    }

    @Deprecated
    public final void suspend() {
        throw new UnsupportedOperationException("Thread.suspend");
    }

    @Deprecated
    public final void resume() {
        throw new UnsupportedOperationException("Thread.resume");
    }
}
