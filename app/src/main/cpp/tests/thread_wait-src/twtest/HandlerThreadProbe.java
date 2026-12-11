package twtest;

import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;

/**
 * HandlerThread is a Guest Java owner over Thread and Looper. Its run()
 * establishes the Looper, blocks in Looper.loop(), dispatches queued work on
 * its GuestTask, and terminates after quit/quitSafely.
 */
public class HandlerThreadProbe {
    private static String check(boolean condition, String name) {
        return name + (condition ? ": OK\n" : ": FAIL\n");
    }

    public static String run() {
        StringBuilder out = new StringBuilder();
        HandlerThread idle = new HandlerThread("idle-worker");
        out.append(check(idle.getLooper() == null,
                "handler-thread-unstarted-looper-null"));
        out.append(check(!idle.quit(),
                "handler-thread-unstarted-quit-false"));

        final boolean[] prepared = new boolean[1];
        final boolean[] dispatched = new boolean[1];
        final boolean[] delayedDispatched = new boolean[1];
        final boolean[] safeQuit = new boolean[1];
        final int[] dispatchThreadId = new int[1];

        HandlerThread thread = new HandlerThread("handler-worker") {
            @Override
            protected void onLooperPrepared() {
                prepared[0] = true;
            }
        };
        thread.start();

        Looper looper = thread.getLooper();
        out.append(check(looper != null, "handler-thread-looper"));
        out.append(check(looper != null && looper.getThread() == thread,
                "handler-thread-looper-owner"));
        out.append(check(prepared[0], "handler-thread-on-prepared"));
        out.append(check(thread.getThreadId() >= 0, "handler-thread-native-id"));

        if (looper != null) {
            Handler handler = new Handler(looper);
            final HandlerThread owner = thread;
            handler.postDelayed(new Runnable() {
                @Override
                public void run() {
                    delayedDispatched[0] = true;
                }
            }, 60000L);
            handler.post(new Runnable() {
                @Override
                public void run() {
                    dispatched[0] = true;
                    dispatchThreadId[0] = owner.getThreadId();
                    safeQuit[0] = owner.quitSafely();
                }
            });
        }

        for (int i = 0; i < 300 && thread.isAlive(); i++) {
            try {
                Thread.sleep(10L);
            } catch (InterruptedException interrupted) {
                Thread.currentThread().interrupt();
                break;
            }
        }

        out.append(check(dispatched[0], "handler-thread-dispatch"));
        out.append(check(safeQuit[0], "handler-thread-safe-quit-result"));
        out.append(check(!delayedDispatched[0],
                "handler-thread-quit-safely-removes-future"));
        out.append(check(dispatchThreadId[0] >= 0,
                "handler-thread-dispatch-identity"));
        out.append(check(!thread.isAlive(),
                "handler-thread-terminated:" + thread.getState()));
        out.append(check(thread.getThreadId() == -1,
                "handler-thread-native-id-cleared"));

        HandlerThread directQuit = new HandlerThread("direct-quit", -10);
        directQuit.start();
        boolean hadLooper = directQuit.getLooper() != null;
        boolean quit = directQuit.quit();
        try {
            directQuit.join(3000L);
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        }
        out.append(check(hadLooper && quit && !directQuit.isAlive(),
                "handler-thread-direct-quit"));
        return out.toString();
    }
}
