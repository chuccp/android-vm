package twtest;

/**
 * Guest Java facade over VM-owned runtime primitives.
 */
public class PrimitiveFacadeProbe {
    private static String check(boolean condition, String name) {
        return name + (condition ? ": OK\n" : ": FAIL\n");
    }

    public static String run() {
        StringBuilder out = new StringBuilder();

        VmAtomic<String> atomic = new VmAtomic<String>("a");
        try {
            out.append(check("a".equals(atomic.get()), "primitive-atomic-get"));
            atomic.set("b");
            out.append(check(atomic.compareAndSet("b", "c"), "primitive-atomic-cas"));
            out.append(check("c".equals(atomic.getAndSet("d")), "primitive-atomic-exchange"));
            out.append(check("d".equals(atomic.get()), "primitive-atomic-final"));
        } finally {
            atomic.close();
        }
        out.append(check(!atomic.isOpen(), "primitive-atomic-close"));

        VmFence.acquire();
        VmFence.release();
        VmFence.acqRel();
        VmFence.seqCst();
        VmFence.signal();
        out.append(check(true, "primitive-fences"));

        VmMutex mutex = new VmMutex();
        try {
            mutex.lock();
            out.append(check(!mutex.tryLock(), "primitive-mutex-owned"));
            mutex.unlock();
            out.append(check(mutex.tryLock(), "primitive-mutex-try"));
            mutex.unlock();
        } finally {
            mutex.close();
        }

        VmSharedMutex shared = new VmSharedMutex();
        try {
            shared.lockShared();
            shared.unlockShared();
            shared.lock();
            shared.unlock();
            out.append(check(true, "primitive-shared-mutex"));
        } finally {
            shared.close();
        }

        VmMutex waitMutex = new VmMutex();
        VmCondVar condition = new VmCondVar();
        try {
            waitMutex.lock();
            boolean signalled = condition.await(waitMutex, 20L);
            waitMutex.unlock();
            out.append(check(!signalled, "primitive-condvar-timeout"));
        } catch (InterruptedException error) {
            out.append("primitive-condvar-timeout: FAIL interrupted\n");
        } finally {
            condition.close();
            waitMutex.close();
        }

        VmTimerQueue timers = new VmTimerQueue();
        long[] expired = new long[3];
        try {
            long now = System.nanoTime();
            timers.schedule(11L, now, 77L);
            timers.schedule(12L, now + 5000000000L, 88L);
            out.append(check(timers.cancel(12L), "primitive-timer-cancel"));
            boolean polled = timers.pollExpired(now + 1000000L, expired);
            out.append(check(polled && expired[0] == 11L && expired[2] == 77L,
                    "primitive-timer-poll"));
            out.append(check(timers.size() == 0, "primitive-timer-empty"));
        } finally {
            timers.close();
        }

        CarrierThreadHandle carrier = new CarrierThreadHandle();
        try {
            out.append(check(CarrierThreadHandle.hardwareConcurrency() >= 1,
                    "primitive-carrier-cpu"));
            boolean rejected = false;
            try {
                carrier.start(new Runnable() {
                    public void run() {
                    }
                });
            } catch (UnsupportedOperationException expected) {
                rejected = true;
            }
            out.append(check(rejected, "primitive-carrier-gmp-guard"));
        } finally {
            carrier.close();
        }
        return out.toString();
    }
}
