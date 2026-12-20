package android.os;

/** Ordered guest message list with idle handlers and quit semantics. */
public final class MessageQueue {
    public interface IdleHandler {
        boolean queueIdle();
    }

    private Message mMessages;
    private boolean mQuitting;
    private IdleHandler[] mIdleHandlers = new IdleHandler[0];

    MessageQueue() {
    }

    boolean enqueueMessage(Message message, long when) {
        return enqueueMessage(message, when, false);
    }

    boolean enqueueMessageFront(Message message) {
        return enqueueMessage(message, 0, true);
    }

    private synchronized boolean enqueueMessage(Message message, long when, boolean front) {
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
            notifyAll();
            VmLooper.wake();
            return true;
        }

        Message previous = mMessages;
        while (previous.next != null && previous.next.when <= when) {
            previous = previous.next;
        }
        message.next = previous.next;
        previous.next = message;
        notifyAll();
        VmLooper.wake();
        return true;
    }

    /** Virtual-time queue step used by Looper.loop and stage-driven guest execution. */
    synchronized Message next() {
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
    synchronized Message nextDue() {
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

    /**
     * Blocking dequeue used by Looper.loop. Producers and quit wake this
     * monitor, so a message thread does not poll or spin on a carrier.
     */
    synchronized Message nextBlocking() {
        boolean interrupted = false;
        try {
            for (;;) {
                if (Thread.interrupted()) interrupted = true;
                long now = VmLooper.uptimeMillis();
                Message head = mMessages;
                if (head == null) {
                    runIdleHandlers();
                    head = mMessages;
                }

                if (head != null && head.when <= now) {
                    mMessages = head.next;
                    head.next = null;
                    return head;
                }
                if (mQuitting) return null;

                try {
                    if (head == null) {
                        wait();
                    } else {
                        long delay = head.when - now;
                        wait(delay > 0L ? delay : 1L);
                    }
                } catch (InterruptedException ignored) {
                    interrupted = true;
                }
            }
        } finally {
            if (interrupted) Thread.currentThread().interrupt();
        }
    }

    private void runIdleHandlers() {
        int count = mIdleHandlers.length;
        if (mQuitting || count == 0) return;
        VmLooper.noteIdleRun();
        IdleHandler[] retained = new IdleHandler[count];
        int write = 0;
        for (int i = 0; i < count; i++) {
            IdleHandler handler = mIdleHandlers[i];
            if (handler.queueIdle()) retained[write++] = handler;
        }
        if (write != count) {
            IdleHandler[] next = new IdleHandler[write];
            System.arraycopy(retained, 0, next, 0, write);
            mIdleHandlers = next;
        }
    }

    synchronized void quit(boolean safe) {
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
            notifyAll();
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
        notifyAll();
    }

    synchronized void removeMessages(Handler handler, Runnable callback, Object object,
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

    synchronized boolean hasMessages(Handler handler, int what, Object object, boolean hasObject) {
        for (Message current = mMessages; current != null; current = current.next) {
            if (current.target != handler || current.what != what) continue;
            if (hasObject && current.obj != object) continue;
            return true;
        }
        return false;
    }

    synchronized boolean hasCallbacks(Handler handler, Runnable callback) {
        for (Message current = mMessages; current != null; current = current.next) {
            if (current.target == handler && current.callback == callback) return true;
        }
        return false;
    }

    synchronized void addIdleHandler(IdleHandler handler) {
        if (handler == null) throw new NullPointerException("handler == null");
        IdleHandler[] next = new IdleHandler[mIdleHandlers.length + 1];
        System.arraycopy(mIdleHandlers, 0, next, 0, mIdleHandlers.length);
        next[mIdleHandlers.length] = handler;
        mIdleHandlers = next;
    }

    synchronized void removeIdleHandler(IdleHandler handler) {
        int matches = 0;
        for (IdleHandler candidate : mIdleHandlers) {
            if (candidate == handler) matches++;
        }
        if (matches == 0) return;
        IdleHandler[] next = new IdleHandler[mIdleHandlers.length - matches];
        int out = 0;
        for (IdleHandler candidate : mIdleHandlers) {
            if (candidate != handler) {
                next[out++] = candidate;
            }
        }
        mIdleHandlers = next;
    }
}
