package twtest;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.locks.Condition;
import java.util.concurrent.locks.ReentrantReadWriteLock;

public class ReadWriteLockProbe {
    private static String check(boolean condition, String name) {
        return name + (condition ? ": OK\n" : ": FAIL\n");
    }

    private static void join(Thread thread) {
        try {
            thread.join();
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        }
    }

    public static String run() {
        StringBuilder out = new StringBuilder();
        final ReentrantReadWriteLock lock = new ReentrantReadWriteLock();
        lock.readLock().lock();
        lock.readLock().lock();
        boolean readReentrant = lock.getReadHoldCount() == 2
                && lock.getReadLockCount() == 2;
        lock.readLock().unlock();
        lock.readLock().unlock();
        out.append(check(readReentrant && lock.getReadLockCount() == 0,
                "rw-read-reentrant"));

        lock.writeLock().lock();
        lock.writeLock().lock();
        boolean writeReentrant = lock.getWriteHoldCount() == 2
                && lock.isWriteLockedByCurrentThread();
        lock.writeLock().unlock();
        lock.writeLock().unlock();
        out.append(check(writeReentrant && !lock.isWriteLocked(),
                "rw-write-reentrant"));

        final CountDownLatch writeReady = new CountDownLatch(1);
        final CountDownLatch finishWrite = new CountDownLatch(1);
        Thread writer = new Thread(new Runnable() {
            public void run() {
                lock.writeLock().lock();
                try {
                    writeReady.countDown();
                    try {
                        finishWrite.await();
                    } catch (InterruptedException interrupted) {
                        Thread.currentThread().interrupt();
                    }
                } finally {
                    lock.writeLock().unlock();
                }
            }
        }, "rw-writer");
        writer.start();
        try {
            writeReady.await();
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        }
        boolean readerBlocked = !lock.readLock().tryLock();
        finishWrite.countDown();
        join(writer);
        boolean readerAfterWriter = lock.readLock().tryLock();
        if (readerAfterWriter) lock.readLock().unlock();
        out.append(check(readerBlocked && readerAfterWriter,
                "rw-write-excludes-read"));

        final Condition condition = lock.writeLock().newCondition();
        final boolean[] signalled = new boolean[1];
        Thread conditionWaiter = new Thread(new Runnable() {
            public void run() {
                lock.writeLock().lock();
                try {
                    while (!signalled[0]) condition.await();
                } catch (InterruptedException interrupted) {
                    Thread.currentThread().interrupt();
                } finally {
                    lock.writeLock().unlock();
                }
            }
        }, "rw-condition-waiter");
        conditionWaiter.start();
        lock.writeLock().lock();
        try {
            signalled[0] = true;
            condition.signalAll();
        } finally {
            lock.writeLock().unlock();
        }
        join(conditionWaiter);
        out.append(check(signalled[0] && !conditionWaiter.isAlive(),
                "rw-write-condition"));
        return out.toString();
    }
}
