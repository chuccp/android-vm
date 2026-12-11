package twtest;

import java.util.concurrent.TimeUnit;
import java.util.concurrent.locks.Condition;
import java.util.concurrent.locks.ReentrantLock;

public class LockConditionProbe {
    private static String check(boolean condition, String name) {
        return name + (condition ? ": OK\n" : ": FAIL\n");
    }

    private static void sleep(long millis) {
        try {
            Thread.sleep(millis);
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        }
    }

    private static void join(Thread thread) {
        try {
            thread.join();
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        }
    }

    public static String run() throws InterruptedException {
        StringBuilder out = new StringBuilder();

        final ReentrantLock timed = new ReentrantLock();
        Thread owner = new Thread(new Runnable() {
            public void run() {
                timed.lock();
                try {
                    sleep(80L);
                } finally {
                    timed.unlock();
                }
            }
        }, "lock-timed-owner");
        owner.start();
        sleep(10L);
        boolean acquired = timed.tryLock(5L, TimeUnit.MILLISECONDS);
        if (acquired) timed.unlock();
        join(owner);
        out.append(check(!acquired, "lock-try-timeout"));

        ReentrantLock reentrant = new ReentrantLock(true);
        reentrant.lock();
        reentrant.lock();
        boolean heldTwice = reentrant.getHoldCount() == 2
                && reentrant.isHeldByCurrentThread();
        reentrant.unlock();
        reentrant.unlock();
        out.append(check(heldTwice && !reentrant.isLocked(),
                "lock-reentrant"));
        out.append(check(reentrant.isFair(), "lock-fair-flag"));

        final ReentrantLock fairOrder = new ReentrantLock(true);
        fairOrder.lock();
        final boolean[] firstHeld = new boolean[1];
        final boolean[] orderHeld = new boolean[1];
        Thread fairFirst = new Thread(new Runnable() {
            public void run() {
                fairOrder.lock();
                try {
                    firstHeld[0] = true;
                    sleep(10L);
                } finally {
                    fairOrder.unlock();
                }
            }
        }, "fair-lock-first");
        Thread fairSecond = new Thread(new Runnable() {
            public void run() {
                fairOrder.lock();
                try {
                    orderHeld[0] = firstHeld[0];
                } finally {
                    fairOrder.unlock();
                }
            }
        }, "fair-lock-second");
        fairFirst.start();
        sleep(10L);
        fairSecond.start();
        sleep(10L);
        fairOrder.unlock();
        join(fairFirst);
        join(fairSecond);
        out.append(check(orderHeld[0], "lock-fair-fifo"));

        final ReentrantLock conditionLock = new ReentrantLock();
        final Condition condition = conditionLock.newCondition();
        final boolean[] signalled = new boolean[1];
        Thread waiter = new Thread(new Runnable() {
            public void run() {
                conditionLock.lock();
                try {
                    while (!signalled[0]) condition.await();
                } catch (InterruptedException interrupted) {
                    Thread.currentThread().interrupt();
                } finally {
                    conditionLock.unlock();
                }
            }
        }, "lock-condition-waiter");
        waiter.start();
        sleep(10L);
        conditionLock.lock();
        try {
            signalled[0] = true;
            condition.signalAll();
        } finally {
            conditionLock.unlock();
        }
        join(waiter);
        out.append(check(signalled[0] && !waiter.isAlive(),
                "lock-condition-signal"));

        conditionLock.lock();
        boolean timedOut;
        try {
            timedOut = !condition.await(10L, TimeUnit.MILLISECONDS);
        } finally {
            conditionLock.unlock();
        }
        out.append(check(timedOut, "lock-condition-timeout"));

        final ReentrantLock interruptible = new ReentrantLock();
        final boolean[] interrupted = new boolean[1];
        interruptible.lock();
        Thread blocked = new Thread(new Runnable() {
            public void run() {
                try {
                    interruptible.lockInterruptibly();
                    interruptible.unlock();
                } catch (InterruptedException expected) {
                    interrupted[0] = true;
                }
            }
        }, "lock-interrupt-waiter");
        blocked.start();
        sleep(10L);
        blocked.interrupt();
        interruptible.unlock();
        join(blocked);
        out.append(check(interrupted[0], "lock-interruptible"));
        return out.toString();
    }
}
