package twtest;

import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicLong;
import java.util.concurrent.atomic.AtomicReference;
import java.util.concurrent.atomic.AtomicReferenceArray;

public class AtomicProbe {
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

        final AtomicInteger integer = new AtomicInteger(1);
        out.append(check(integer.getAndIncrement() == 1
                && integer.incrementAndGet() == 3
                && integer.compareAndSet(3, 7)
                && integer.get() == 7, "atomic-integer-basic"));

        Thread[] workers = new Thread[2];
        for (int i = 0; i < workers.length; i++) {
            workers[i] = new Thread(new Runnable() {
                public void run() {
                    for (int count = 0; count < 100; count++) {
                        integer.incrementAndGet();
                    }
                }
            }, "atomic-worker-" + i);
            workers[i].start();
        }
        for (Thread worker : workers) join(worker);
        out.append(check(integer.get() == 207, "atomic-integer-concurrent"));

        AtomicLong longValue = new AtomicLong(5L);
        out.append(check(longValue.getAndAdd(7L) == 5L
                && longValue.compareAndSet(12L, 20L)
                && longValue.get() == 20L, "atomic-long"));

        AtomicBoolean flag = new AtomicBoolean(false);
        out.append(check(!flag.get(), "atomic-boolean-initial"));
        out.append(check(flag.compareAndSet(false, true),
                "atomic-boolean-cas"));
        out.append(check(flag.getAndSet(false) && !flag.get(),
                "atomic-boolean-exchange"));

        Object first = new Object();
        Object second = new Object();
        AtomicReference<Object> reference = new AtomicReference<Object>(first);
        out.append(check(reference.get() == first,
                "atomic-reference-initial"));
        out.append(check(reference.compareAndSet(first, second),
                "atomic-reference-cas"));
        out.append(check(reference.get() == second,
                "atomic-reference-value"));

        AtomicReferenceArray<String> array = new AtomicReferenceArray<String>(2);
        array.set(0, "first");
        out.append(check(array.length() == 2 && "first".equals(array.get(0)),
                "atomic-reference-array-set"));
        out.append(check("first".equals(array.getAndSet(0, "second"))
                        && "second".equals(array.get(0)),
                "atomic-reference-array-exchange"));
        out.append(check(array.compareAndSet(0, "second", "third")
                        && "third".equals(array.get(0)),
                "atomic-reference-array-cas"));
        return out.toString();
    }
}
