package android.app;

import java.util.ArrayList;
import java.util.List;

/**
 * Minimal android.app.QueuedWork: SharedPreferences applies are serialized
 * through this class on Android. Apps and libraries probe it reflectively
 * (e.g. to flush pending writes before process death), so queue() runs work
 * immediately and waitToFinish() completes once no work is outstanding.
 */
public final class QueuedWork {
    private static final List<Runnable> PENDING = new ArrayList<>();

    private QueuedWork() {}

    public static void queue(Runnable work) {
        queue(work, false);
    }

    public static void queue(Runnable work, boolean shouldDelay) {
        if (work == null) return;
        synchronized (PENDING) {
            PENDING.add(work);
        }
        try {
            work.run();
        } finally {
            synchronized (PENDING) {
                PENDING.remove(work);
            }
        }
    }

    public static void waitToFinish() {
        while (true) {
            Runnable next;
            synchronized (PENDING) {
                if (PENDING.isEmpty()) return;
                next = PENDING.remove(0);
            }
            next.run();
        }
    }

    public static boolean hasPendingWork() {
        synchronized (PENDING) {
            return !PENDING.isEmpty();
        }
    }
}