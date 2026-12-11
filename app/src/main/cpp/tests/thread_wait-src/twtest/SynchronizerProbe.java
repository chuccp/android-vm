package twtest;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.CyclicBarrier;
import java.util.concurrent.Phaser;
import java.util.concurrent.Semaphore;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;

public class SynchronizerProbe {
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

    public static String run() {
        StringBuilder out = new StringBuilder();

        final Semaphore semaphore = new Semaphore(0);
        final CountDownLatch acquired = new CountDownLatch(1);
        Thread acquirer = new Thread(new Runnable() {
            public void run() {
                try {
                    semaphore.acquire();
                    acquired.countDown();
                } catch (InterruptedException interrupted) {
                    Thread.currentThread().interrupt();
                }
            }
        }, "semaphore-acquirer");
        acquirer.start();
        sleep(10L);
        semaphore.release();
        join(acquirer);
        out.append(check(acquired.getCount() == 0,
                "semaphore-release-handoff"));

        boolean timedOut = true;
        try {
            timedOut = !new Semaphore(0).tryAcquire(
                    5L, TimeUnit.MILLISECONDS);
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        }
        out.append(check(timedOut, "semaphore-try-timeout"));

        final boolean[] semaphoreInterrupted = new boolean[1];
        Thread interruptedAcquirer = new Thread(new Runnable() {
            public void run() {
                try {
                    new Semaphore(0).acquire();
                } catch (InterruptedException expected) {
                    semaphoreInterrupted[0] = true;
                }
            }
        }, "semaphore-interrupt");
        interruptedAcquirer.start();
        sleep(10L);
        interruptedAcquirer.interrupt();
        join(interruptedAcquirer);
        out.append(check(semaphoreInterrupted[0],
                "semaphore-acquire-interrupt"));

        final Semaphore fair = new Semaphore(1, true);
        fair.acquireUninterruptibly();
        final boolean[] firstEntered = new boolean[1];
        final boolean[] orderHeld = new boolean[1];
        Thread first = new Thread(new Runnable() {
            public void run() {
                fair.acquireUninterruptibly();
                firstEntered[0] = true;
                sleep(10L);
                fair.release();
            }
        }, "semaphore-fair-first");
        Thread second = new Thread(new Runnable() {
            public void run() {
                fair.acquireUninterruptibly();
                orderHeld[0] = firstEntered[0];
                fair.release();
            }
        }, "semaphore-fair-second");
        first.start();
        sleep(10L);
        second.start();
        sleep(10L);
        fair.release();
        join(first);
        join(second);
        out.append(check(orderHeld[0], "semaphore-fair-fifo"));

        final CountDownLatch latch = new CountDownLatch(2);
        final boolean[] latchReleased = new boolean[1];
        Thread latchWaiter = new Thread(new Runnable() {
            public void run() {
                try {
                    latch.await();
                    latchReleased[0] = true;
                } catch (InterruptedException interrupted) {
                    Thread.currentThread().interrupt();
                }
            }
        }, "latch-waiter");
        latchWaiter.start();
        sleep(10L);
        latch.countDown();
        sleep(10L);
        boolean blockedBeforeZero = !latchReleased[0];
        latch.countDown();
        join(latchWaiter);
        out.append(check(blockedBeforeZero && latchReleased[0]
                && latch.getCount() == 0, "latch-count-down"));

        boolean latchTimedOut = true;
        try {
            latchTimedOut = !new CountDownLatch(1).await(
                    5L, TimeUnit.MILLISECONDS);
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        }
        out.append(check(latchTimedOut, "latch-timeout"));

        final CyclicBarrier barrier = new CyclicBarrier(3);
        final boolean[] passed = new boolean[3];
        Thread[] parties = new Thread[3];
        for (int i = 0; i < parties.length; i++) {
            final int slot = i;
            parties[i] = new Thread(new Runnable() {
                public void run() {
                    try {
                        barrier.await();
                        passed[slot] = true;
                    } catch (Exception failure) {
                        passed[slot] = false;
                    }
                }
            }, "barrier-" + i);
            parties[i].start();
        }
        for (Thread party : parties) join(party);
        out.append(check(passed[0] && passed[1] && passed[2],
                "cyclic-barrier-release"));

        final Phaser phaser = new Phaser(3);
        final boolean[] advanced = new boolean[3];
        Thread[] phases = new Thread[3];
        for (int i = 0; i < phases.length; i++) {
            final int slot = i;
            phases[i] = new Thread(new Runnable() {
                public void run() {
                    advanced[slot] = phaser.arriveAndAwaitAdvance() == 1;
                }
            }, "phaser-" + i);
            phases[i].start();
        }
        for (Thread phase : phases) join(phase);
        out.append(check(advanced[0] && advanced[1] && advanced[2]
                && phaser.getPhase() == 1, "phaser-phase-advance"));

        final boolean[] onAdvanceCalled = new boolean[1];
        final Phaser terminating = new Phaser(2) {
            protected boolean onAdvance(int phase, int registeredParties) {
                onAdvanceCalled[0] = true;
                return true;
            }
        };
        Thread termOne = new Thread(new Runnable() {
            public void run() {
                terminating.arriveAndAwaitAdvance();
            }
        }, "phaser-terminal-1");
        Thread termTwo = new Thread(new Runnable() {
            public void run() {
                terminating.arriveAndAwaitAdvance();
            }
        }, "phaser-terminal-2");
        termOne.start();
        termTwo.start();
        join(termOne);
        join(termTwo);
        out.append(check(onAdvanceCalled[0] && terminating.isTerminated(),
                "phaser-terminal"));

        boolean phaserTimedOut = true;
        try {
            new Phaser(1).awaitAdvanceInterruptibly(
                    0, 5L, TimeUnit.MILLISECONDS);
            phaserTimedOut = false;
        } catch (TimeoutException expected) {
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        }
        out.append(check(phaserTimedOut, "phaser-timeout"));

        final Phaser stuck = new Phaser(1);
        final boolean[] phaserInterrupted = new boolean[1];
        Thread phaserWaiter = new Thread(new Runnable() {
            public void run() {
                try {
                    stuck.awaitAdvanceInterruptibly(0);
                } catch (InterruptedException expected) {
                    phaserInterrupted[0] = true;
                }
            }
        }, "phaser-interrupt");
        phaserWaiter.start();
        sleep(10L);
        phaserWaiter.interrupt();
        join(phaserWaiter);
        out.append(check(phaserInterrupted[0], "phaser-interrupt"));
        return out.toString();
    }
}
