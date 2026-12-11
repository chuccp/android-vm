package java.lang;

/**
 * Guest Java thread-group state and traversal.
 *
 * <p>The VM only supplies the active thread snapshot. Membership, parent-child
 * relationships, enumeration and uncaught-exception composition stay in Java.
 */
public class ThreadGroup implements Thread.UncaughtExceptionHandler {
    private static ThreadGroup systemGroup;

    private final String name;
    private final ThreadGroup parent;
    private ThreadGroup[] groups = new ThreadGroup[0];
    private Thread[] threads = new Thread[0];
    private int maxPriority;
    private boolean daemon;
    private boolean destroyed;

    private ThreadGroup() {
        this.name = "system";
        this.parent = null;
        this.maxPriority = Thread.MAX_PRIORITY;
    }

    public ThreadGroup(String name) {
        this(currentGroup(), name);
    }

    public ThreadGroup(ThreadGroup parent, String name) {
        if (parent == null) throw new NullPointerException("parent");
        if (name == null) throw new NullPointerException("name");
        synchronized (parent) {
            parent.checkAccess();
            this.parent = parent;
            this.name = name;
            this.daemon = parent.daemon;
            this.maxPriority = min(parent.maxPriority, Thread.MAX_PRIORITY);
            parent.groups = append(parent.groups, this);
        }
    }

    static synchronized ThreadGroup getSystemGroup() {
        if (systemGroup == null) systemGroup = new ThreadGroup();
        return systemGroup;
    }

    private static ThreadGroup currentGroup() {
        Thread thread = Thread.currentThread();
        return thread != null ? thread.getThreadGroup() : getSystemGroup();
    }

    public final String getName() {
        return name;
    }

    public final ThreadGroup getParent() {
        return parent;
    }

    public final boolean parentOf(ThreadGroup group) {
        for (ThreadGroup current = group; current != null; current = current.parent) {
            if (current == this) return true;
        }
        return false;
    }

    public final int getMaxPriority() {
        return maxPriority;
    }

    public final synchronized void setMaxPriority(int priority) {
        checkAccess();
        maxPriority = max(Thread.MIN_PRIORITY, min(priority, Thread.MAX_PRIORITY));
        for (ThreadGroup group : groups) group.setMaxPriority(maxPriority);
    }

    public final synchronized boolean isDaemon() {
        return daemon;
    }

    public final synchronized void setDaemon(boolean daemon) {
        checkAccess();
        this.daemon = daemon;
    }

    public final synchronized boolean isDestroyed() {
        return destroyed;
    }

    public int activeCount() {
        return activeThreads(true).length;
    }

    public int enumerate(Thread[] list) {
        return enumerate(list, true);
    }

    public synchronized int enumerate(Thread[] list, boolean recurse) {
        if (list == null) throw new NullPointerException("list");
        Thread[] snapshot = activeThreads(recurse);
        int count = 0;
        for (Thread thread : snapshot) {
            if (count >= list.length) break;
            list[count++] = thread;
        }
        return count;
    }

    public int enumerate(ThreadGroup[] list) {
        return enumerate(list, true);
    }

    public int activeGroupCount() {
        return countGroups(true);
    }

    public synchronized int enumerate(ThreadGroup[] list, boolean recurse) {
        if (list == null) throw new NullPointerException("list");
        int count = 0;
        for (ThreadGroup group : groups) {
            if (count >= list.length) break;
            list[count++] = group;
            if (recurse) count += group.enumerate(list, count, true);
        }
        return count;
    }

    private synchronized int enumerate(ThreadGroup[] list, int offset, boolean recurse) {
        int count = 0;
        for (int i = 0; i < groups.length; i++) {
            ThreadGroup group = groups[i];
            if (offset + count >= list.length) break;
            list[offset + count++] = group;
            if (recurse) count += group.enumerate(list, offset + count, true);
        }
        return count;
    }

    private synchronized int countGroups(boolean recurse) {
        int count = groups.length;
        if (recurse) {
            for (ThreadGroup group : groups) count += group.countGroups(true);
        }
        return count;
    }

    private Thread[] activeThreads(boolean recurse) {
        Thread[] all = Thread.snapshotThreads();
        if (all == null || all.length == 0) return new Thread[0];
        int count = 0;
        for (Thread thread : all) {
            if (thread != null && thread.isAlive()) {
                ThreadGroup group = thread.getThreadGroup();
                if (group == this || (recurse && group != null && parentOf(group))) {
                    count++;
                }
            }
        }
        Thread[] alive = new Thread[count];
        int out = 0;
        for (Thread thread : all) {
            if (thread != null && thread.isAlive()) {
                ThreadGroup group = thread.getThreadGroup();
                if (group == this || (recurse && group != null && parentOf(group))) {
                    alive[out++] = thread;
                }
            }
        }
        return alive;
    }

    @Override
    public void uncaughtException(Thread thread, Throwable throwable) {
        if (parent != null) {
            parent.uncaughtException(thread, throwable);
            return;
        }
        Thread.UncaughtExceptionHandler handler = Thread.getDefaultUncaughtExceptionHandler();
        if (handler != null && handler != this) {
            handler.uncaughtException(thread, throwable);
            return;
        }
        if (!(throwable instanceof ThreadDeath)) {
            System.err.print("Exception in thread \"" + thread.getName() + "\" ");
            throwable.printStackTrace(System.err);
        }
    }

    void addUnstarted(Thread thread) {
        synchronized (this) {
            checkAccess();
            threads = append(threads, thread);
        }
    }

    void remove(Thread thread) {
        synchronized (this) {
            threads = remove(threads, thread);
        }
    }

    public final void interrupt() {
        Thread[] snapshot = activeThreads(true);
        for (Thread thread : snapshot) thread.interrupt();
    }

    public void list() {
        Thread[] snapshot = activeThreads(true);
        System.out.println(toString());
        for (Thread thread : snapshot) System.out.println("   " + thread);
    }

    @Deprecated
    public final void stop() {
        throw new UnsupportedOperationException("ThreadGroup.stop");
    }

    @Deprecated
    public final void suspend() {
        throw new UnsupportedOperationException("ThreadGroup.suspend");
    }

    @Deprecated
    public final void resume() {
        throw new UnsupportedOperationException("ThreadGroup.resume");
    }

    @Deprecated
    public final void destroy() {
        synchronized (this) {
            if (destroyed) throw new IllegalThreadStateException();
            if (activeCount() > 0) throw new IllegalThreadStateException();
            for (ThreadGroup group : groups) group.destroy();
            destroyed = true;
            if (parent != null) parent.groups = remove(parent.groups, this);
        }
    }

    public final void checkAccess() {
        // The VM has no SecurityManager layer.
    }

    @Override
    public String toString() {
        return getClass().getName() + "[name=" + name + ",maxpri=" + maxPriority + "]";
    }

    private static ThreadGroup[] append(ThreadGroup[] source, ThreadGroup value) {
        ThreadGroup[] next = new ThreadGroup[source.length + 1];
        System.arraycopy(source, 0, next, 0, source.length);
        next[source.length] = value;
        return next;
    }

    private static Thread[] append(Thread[] source, Thread value) {
        Thread[] next = new Thread[source.length + 1];
        System.arraycopy(source, 0, next, 0, source.length);
        next[source.length] = value;
        return next;
    }

    private static ThreadGroup[] remove(ThreadGroup[] source, ThreadGroup value) {
        int matches = 0;
        for (ThreadGroup candidate : source) {
            if (candidate == value) matches++;
        }
        if (matches == 0) return source;
        ThreadGroup[] next = new ThreadGroup[source.length - matches];
        int out = 0;
        for (ThreadGroup candidate : source) {
            if (candidate != value) next[out++] = candidate;
        }
        return next;
    }

    private static Thread[] remove(Thread[] source, Thread value) {
        int matches = 0;
        for (Thread candidate : source) {
            if (candidate == value) matches++;
        }
        if (matches == 0) return source;
        Thread[] next = new Thread[source.length - matches];
        int out = 0;
        for (Thread candidate : source) {
            if (candidate != value) next[out++] = candidate;
        }
        return next;
    }

    private static int min(int left, int right) {
        return left < right ? left : right;
    }

    private static int max(int left, int right) {
        return left > right ? left : right;
    }
}
