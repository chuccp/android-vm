package java.util.concurrent.locks;

/**
 * Reentrant read/write lock using the VM monitor. Read locks may be shared and
 * are reentrant per thread; a writer has exclusive ownership and is reentrant.
 */
public class ReentrantReadWriteLock implements ReadWriteLock {
    private final Object monitor = new Object();
    private final ReadLock readerLock = new ReadLock(this);
    private final WriteLock writerLock = new WriteLock(this);
    private final ThreadLocal<int[]> readHoldCount = new ThreadLocal<int[]>() {
        @Override
        protected int[] initialValue() {
            return new int[1];
        }
    };

    private int readCount;
    private int writeCount;
    private Thread writeOwner;

    public ReentrantReadWriteLock() {
    }

    public ReentrantReadWriteLock(boolean fair) {
    }

    @Override
    public ReadLock readLock() {
        return readerLock;
    }

    @Override
    public WriteLock writeLock() {
        return writerLock;
    }

    public final int getReadLockCount() {
        synchronized (monitor) {
            return readCount;
        }
    }

    public final int getReadHoldCount() {
        return readHoldCount.get()[0];
    }

    public final boolean isWriteLocked() {
        synchronized (monitor) {
            return writeCount > 0;
        }
    }

    public final Thread getWriteLockOwner() {
        synchronized (monitor) {
            return writeOwner;
        }
    }

    public final int getWriteHoldCount() {
        synchronized (monitor) {
            return writeOwner == Thread.currentThread() ? writeCount : 0;
        }
    }

    public final boolean isWriteLockedByCurrentThread() {
        return getWriteHoldCount() > 0;
    }

    private void acquireRead() {
        synchronized (monitor) {
            Thread current = Thread.currentThread();
            while (writeCount > 0 && writeOwner != current) {
                try {
                    monitor.wait();
                } catch (InterruptedException interrupted) {
                    current.interrupt();
                }
            }
            readCount++;
            int[] holds = readHoldCount.get();
            holds[0]++;
        }
    }

    private void releaseRead() {
        synchronized (monitor) {
            int[] holds = readHoldCount.get();
            if (holds[0] <= 0) throw new IllegalMonitorStateException();
            holds[0]--;
            readCount--;
            if (readCount == 0) monitor.notifyAll();
        }
    }

    private boolean tryAcquireRead() {
        synchronized (monitor) {
            if (writeCount > 0 && writeOwner != Thread.currentThread()) return false;
            readCount++;
            readHoldCount.get()[0]++;
            return true;
        }
    }

    private void acquireWrite() {
        synchronized (monitor) {
            Thread current = Thread.currentThread();
            while ((writeCount > 0 && writeOwner != current)
                    || (writeCount == 0 && readCount > 0)) {
                try {
                    monitor.wait();
                } catch (InterruptedException interrupted) {
                    current.interrupt();
                }
            }
            if (writeOwner == current) {
                writeCount++;
            } else {
                writeOwner = current;
                writeCount = 1;
            }
        }
    }

    private void releaseWrite() {
        synchronized (monitor) {
            if (writeOwner != Thread.currentThread() || writeCount <= 0) {
                throw new IllegalMonitorStateException();
            }
            writeCount--;
            if (writeCount == 0) {
                writeOwner = null;
                monitor.notifyAll();
            }
        }
    }

    private boolean tryAcquireWrite() {
        synchronized (monitor) {
            Thread current = Thread.currentThread();
            if (writeCount > 0 && writeOwner != current) return false;
            if (writeCount == 0 && readCount > 0) return false;
            if (writeOwner == current) {
                writeCount++;
            } else {
                writeOwner = current;
                writeCount = 1;
            }
            return true;
        }
    }

    public static final class ReadLock implements Lock {
        private final ReentrantReadWriteLock owner;

        ReadLock(ReentrantReadWriteLock owner) {
            this.owner = owner;
        }

        @Override
        public void lock() {
            owner.acquireRead();
        }

        @Override
        public void unlock() {
            owner.releaseRead();
        }

        @Override
        public boolean tryLock() {
            return owner.tryAcquireRead();
        }

        @Override
        public Condition newCondition() {
            throw new UnsupportedOperationException("Read locks do not support conditions");
        }
    }

    public static final class WriteLock implements Lock {
        private final ReentrantReadWriteLock owner;

        WriteLock(ReentrantReadWriteLock owner) {
            this.owner = owner;
        }

        @Override
        public void lock() {
            owner.acquireWrite();
        }

        @Override
        public void unlock() {
            owner.releaseWrite();
        }

        @Override
        public boolean tryLock() {
            return owner.tryAcquireWrite();
        }

        @Override
        public Condition newCondition() {
            return new WriteCondition(owner);
        }
    }

    /**
     * Conditions on this lock share the write-lock monitor. This is enough for
     * the AndroidX emoji initialization paths and for simple producer/consumer
     * helpers; timed waits are not modeled until a caller actually needs them.
     */
    private static final class WriteCondition implements Condition {
        private final ReentrantReadWriteLock owner;

        WriteCondition(ReentrantReadWriteLock owner) {
            this.owner = owner;
        }

        @Override
        public void await() {
            synchronized (owner.monitor) {
                boolean held = owner.writeOwner == Thread.currentThread();
                if (!held) throw new IllegalMonitorStateException();
                int holdCount = owner.writeCount;
                owner.writeCount = 0;
                owner.writeOwner = null;
                owner.monitor.notifyAll();
                try {
                    owner.monitor.wait();
                } catch (InterruptedException interrupted) {
                    Thread.currentThread().interrupt();
                } finally {
                    owner.acquireWrite();
                    for (int i = 1; i < holdCount; i++) owner.acquireWrite();
                }
            }
        }

        @Override
        public void signal() {
            synchronized (owner.monitor) {
                if (owner.writeOwner != Thread.currentThread()) {
                    throw new IllegalMonitorStateException();
                }
                owner.monitor.notify();
            }
        }

        @Override
        public void signalAll() {
            synchronized (owner.monitor) {
                if (owner.writeOwner != Thread.currentThread()) {
                    throw new IllegalMonitorStateException();
                }
                owner.monitor.notifyAll();
            }
        }
    }
}
