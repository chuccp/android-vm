package android.view;

import java.util.ArrayDeque;

/** Queue that delivers native input events to a registered callback. */
public final class InputQueue {
    public interface Callback {
        void onInputQueueCreated(InputQueue queue);
        void onInputQueueDestroyed(InputQueue queue);
    }

    private final ArrayDeque<InputEvent> events = new ArrayDeque<InputEvent>();
    private Callback callback;
    private boolean destroyed;

    InputQueue() { }

    void setCallback(Callback callback) {
        this.callback = callback;
        if (callback != null) callback.onInputQueueCreated(this);
    }

    void enqueue(InputEvent event) {
        if (!destroyed && event != null) events.addLast(event);
    }

    InputEvent poll() { return events.pollFirst(); }

    void destroy() {
        if (destroyed) return;
        destroyed = true;
        events.clear();
        if (callback != null) callback.onInputQueueDestroyed(this);
    }
}
