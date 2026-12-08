package android.os;

import java.util.ArrayList;

/** Ordered guest message list with idle handlers and quit semantics. */
public final class MessageQueue {
    public interface IdleHandler {
        boolean queueIdle();
    }

    private Message mMessages;
    private boolean mQuitting;
    private final ArrayList<IdleHandler> mIdleHandlers = new ArrayList<>();

    MessageQueue() {
    }

    boolean enqueueMessage(Message message, long when) {
        return enqueueMessage(message, when, false);
    }

    boolean enqueueMessageFront(Message message) {
        return enqueueMessage(message, 0, true);
    }

    private boolean enqueueMessage(Message message, long when, boolean front) {
        if (message.target == null) {
            throw new IllegalArgumentException("Message must have a target.");
        }
        if (message.isInUse()) {
            throw new IllegalStateException("This message is already in use.");
        }
        if (mQuitting) {
            message.recycleUnchecked();
            return false;
        }

        message.when = front ? 0 : when;
        message.next = null;
        message.markInUse();
        if (front || mMessages == null || when < mMessages.when) {
            message.next = mMessages;
            mMessages = message;
            return true;
        }

        Message previous = mMessages;
        while (previous.next != null && previous.next.when <= when) {
            previous = previous.next;
        }
        message.next = previous.next;
        previous.next = message;
        return true;
    }

    /** Virtual-time queue step used by Looper.loop and stage-driven guest execution. */
    Message next() {
        Message head = mMessages;
        if (head == null || head.when > VmLooper.uptimeMillis()) {
            runIdleHandlers();
            head = mMessages;
            if (head == null) return null;
        }
        mMessages = head.next;
        head.next = null;
        return head;
    }

    /** Real-time queue step used by the host session pump. */
    Message nextDue() {
        Message head = mMessages;
        if (head == null || head.when > VmLooper.uptimeMillis()) {
            runIdleHandlers();
            head = mMessages;
            if (head == null || head.when > VmLooper.uptimeMillis()) return null;
        }
        mMessages = head.next;
        head.next = null;
        return head;
    }

    private void runIdleHandlers() {
        if (mQuitting || mIdleHandlers.isEmpty()) return;
        VmLooper.noteIdleRun();
        int count = mIdleHandlers.size();
        int write = 0;
        for (int i = 0; i < count; i++) {
            IdleHandler handler = mIdleHandlers.get(i);
            if (handler.queueIdle()) mIdleHandlers.set(write++, handler);
        }
        if (write < count) mIdleHandlers.subList(write, count).clear();
    }

    void quit(boolean safe) {
        mQuitting = true;
        if (!safe) {
            Message current = mMessages;
            mMessages = null;
            while (current != null) {
                Message next = current.next;
                current.next = null;
                current.recycleUnchecked();
                current = next;
            }
            return;
        }

        long now = VmLooper.uptimeMillis();
        Message previous = null;
        Message current = mMessages;
        while (current != null) {
            Message next = current.next;
            if (current.when > now) {
                if (previous == null) {
                    mMessages = next;
                } else {
                    previous.next = next;
                }
                current.next = null;
                current.recycleUnchecked();
            } else {
                previous = current;
            }
            current = next;
        }
    }

    void removeMessages(Handler handler, Runnable callback, Object object,
                        int what, boolean hasWhat, boolean hasObject) {
        Message previous = null;
        Message current = mMessages;
        while (current != null) {
            Message next = current.next;
            boolean match = handler == null || current.target == handler;
            if (match && callback != null) match = current.callback == callback;
            if (match && hasWhat) match = current.what == what;
            if (match && hasObject) match = current.obj == object;
            if (match) {
                if (previous == null) {
                    mMessages = next;
                } else {
                    previous.next = next;
                }
                current.next = null;
                current.recycleUnchecked();
            } else {
                previous = current;
            }
            current = next;
        }
    }

    boolean hasMessages(Handler handler, int what, Object object, boolean hasObject) {
        for (Message current = mMessages; current != null; current = current.next) {
            if (current.target != handler || current.what != what) continue;
            if (hasObject && current.obj != object) continue;
            return true;
        }
        return false;
    }

    boolean hasCallbacks(Handler handler, Runnable callback) {
        for (Message current = mMessages; current != null; current = current.next) {
            if (current.target == handler && current.callback == callback) return true;
        }
        return false;
    }

    void addIdleHandler(IdleHandler handler) {
        if (handler == null) throw new NullPointerException("handler == null");
        mIdleHandlers.add(handler);
    }

    void removeIdleHandler(IdleHandler handler) {
        for (int i = 0; i < mIdleHandlers.size(); i++) {
            if (mIdleHandlers.get(i) == handler) {
                mIdleHandlers.remove(i);
                return;
            }
        }
    }
}
