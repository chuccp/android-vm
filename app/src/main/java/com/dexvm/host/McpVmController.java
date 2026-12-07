package com.dexvm.host;

import java.lang.ref.WeakReference;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

/**
 * Bridges the MCP worker thread to the live VM UI state.
 *
 * The MCP HTTP server owns worker threads; all View/NativeBridge interaction must
 * stay on the Activity main thread. Failures are propagated to the caller rather
 * than being hidden behind a best-effort Intent.
 */
final class McpVmController {
    interface Action<T> {
        T run(MainActivity activity) throws Exception;
    }

    private static volatile WeakReference<MainActivity> activityRef;

    static void attach(MainActivity activity) {
        activityRef = new WeakReference<>(activity);
    }

    static void detach(MainActivity activity) {
        WeakReference<MainActivity> ref = activityRef;
        if (ref != null && ref.get() == activity) activityRef = null;
    }

    static MainActivity activity() {
        WeakReference<MainActivity> ref = activityRef;
        MainActivity activity = ref == null ? null : ref.get();
        if (activity == null || activity.isFinishing() || activity.isDestroyed()) {
            throw new IllegalStateException("VM activity is not available");
        }
        return activity;
    }

    static <T> T call(Action<T> action) throws Exception {
        MainActivity activity = activity();
        if (Thread.currentThread() == activity.getMainLooper().getThread()) {
            return action.run(activity);
        }
        CountDownLatch done = new CountDownLatch(1);
        AtomicReference<T> value = new AtomicReference<>();
        AtomicReference<Throwable> failure = new AtomicReference<>();
        activity.runOnUiThread(() -> {
            try {
                value.set(action.run(activity));
            } catch (Throwable error) {
                failure.set(error);
            } finally {
                done.countDown();
            }
        });
        if (!done.await(30, TimeUnit.SECONDS)) {
            throw new IllegalStateException("VM main thread did not respond");
        }
        Throwable error = failure.get();
        if (error instanceof Exception) throw (Exception) error;
        if (error != null) throw new IllegalStateException(error);
        return value.get();
    }

    private McpVmController() {
    }
}
