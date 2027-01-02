package android.os;

/** Ordered guest message list with idle handlers and quit semantics. */
public final class MessageQueue {
    public interface IdleHandler {
        boolean queueIdle();
    }

    /** AOSP MessageQueue.OnFileDescriptorEventListener：监听 fd 就绪事件。 */
    public interface OnFileDescriptorEventListener {
        int EVENT_INPUT = 1;
        int EVENT_OUTPUT = 2;
        int EVENT_ERROR = 4;
        int onFileDescriptorEvents(java.io.FileDescriptor fd, int events);
    }

    private java.util.ArrayList<OnFileDescriptorEventListener> mFdListeners;

    private Message mMessages;
    private int mNextBarrierToken;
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

    /**
     * AOSP MessageQueue.postSyncBarrier()：插入同步屏障消息（target==null）。
     * 屏障阻止其后所有同步消息派发，直到 removeSyncBarrier(token)。
     */
    public int postSyncBarrier() {
        return postSyncBarrier(VmLooper.uptimeMillis());
    }

    private synchronized int postSyncBarrier(long when) {
        final int token = mNextBarrierToken++;
        final Message msg = Message.obtain();
        msg.markInUse();
        msg.when = when;
        msg.arg1 = token;

        Message prev = null;
        Message pos = mMessages;
        if (when != 0) {
            while (pos != null && pos.when <= when) {
                prev = pos;
                pos = pos.next;
            }
        }
        msg.next = pos;
        if (prev != null) {
            prev.next = msg;
        } else {
            mMessages = msg;
        }
        notifyAll();
        VmLooper.wake();
        return token;
    }

    /** AOSP MessageQueue.removeSyncBarrier(int)：移除指定 token 的同步屏障。 */
    public synchronized void removeSyncBarrier(int token) {
        Message prev = null;
        Message current = mMessages;
        while (current != null && (current.target != null || current.arg1 != token)) {
            prev = current;
            current = current.next;
        }
        if (current == null) {
            throw new IllegalStateException("The specified message queue synchronization "
                    + " barrier token has not been posted or has already been removed.");
        }
        final boolean needWake = prev == null;
        if (prev != null) {
            prev.next = current.next;
        } else {
            mMessages = current.next;
        }
        current.next = null;
        current.recycleUnchecked();
        if (needWake) {
            notifyAll();
            VmLooper.wake();
        }
    }

    /**
     * 取出 now 时刻可派发的消息；若队首是同步屏障，则只允许越过屏障派发
     * 异步消息（FLAG_ASYNCHRONOUS），其余同步消息继续被屏障阻挡。
     */
    private Message dequeueDueLocked(long now) {
        Message head = mMessages;
        if (head == null || head.when > now) return null;
        if (head.target == null) {
            Message prev = head;
            Message msg = head.next;
            while (msg != null && !msg.isAsynchronous()) {
                prev = msg;
                msg = msg.next;
            }
            if (msg == null || msg.when > now) return null;
            prev.next = msg.next;
            msg.next = null;
            return msg;
        }
        mMessages = head.next;
        head.next = null;
        return head;
    }

    /** Virtual-time queue step used by Looper.loop and stage-driven guest execution. */
    synchronized Message next() {
        long now = VmLooper.uptimeMillis();
        Message head = dequeueDueLocked(now);
        if (head == null) {
            runIdleHandlers();
            head = dequeueDueLocked(VmLooper.uptimeMillis());
        }
        return head;
    }

    /** Real-time queue step used by the host session pump. */
    synchronized Message nextDue() {
        long now = VmLooper.uptimeMillis();
        Message head = dequeueDueLocked(now);
        if (head == null) {
            runIdleHandlers();
            head = dequeueDueLocked(VmLooper.uptimeMillis());
        }
        return head;
    }

    /**
     * Blocking dequeue used by Looper.loop. Producers and quit wake this
     * monitor, so a message thread does not poll or spin on a carrier.
     */
    synchronized Message nextBlocking() {
        boolean interrupted = false;
        boolean idleDispatched = false;
        try {
            for (;;) {
                if (Thread.interrupted()) interrupted = true;
                long now = VmLooper.uptimeMillis();
                Message msg = dequeueDueLocked(now);
                if (msg != null) {
                    return msg;
                }
                // AOSP MessageQueue.next()：没有到期消息时（含队首在未来或队列为空），
                // 先执行 IdleHandler，再进入阻塞等待。
                if (!idleDispatched && !mQuitting) {
                    idleDispatched = true;
                    runIdleHandlers();
                    msg = dequeueDueLocked(VmLooper.uptimeMillis());
                    if (msg != null) return msg;
                    now = VmLooper.uptimeMillis();
                }
                Message head = mMessages;
                if (mQuitting) return null;
                try {
                    if (head == null) {
                        wait();
                    } else if (head.target == null) {
                        // 同步屏障阻挡：等待 removeSyncBarrier 或新消息入队唤醒。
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

    public synchronized Message peekForDebug() { return mMessages; }

    /** 从队列摘出消息但不回收（供 ActivityThread 取回待处理事务后派发）。 */
    public synchronized boolean removeForDispatch(Message message) {
        if (message == null) return false;
        Message previous = null;
        Message current = mMessages;
        while (current != null) {
            if (current == message) {
                if (previous == null) {
                    mMessages = current.next;
                } else {
                    previous.next = current.next;
                }
                current.next = null;
                return true;
            }
            previous = current;
            current = current.next;
        }
        return false;
    }

    /** 回收已派发的事务消息（调用方必须已经从队列摘出）。 */
    public void recycleDispatched(Message message) {
        if (message != null) message.recycleUnchecked();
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

    public void addOnFileDescriptorEventListener(java.io.FileDescriptor fd, int events,
            OnFileDescriptorEventListener listener) {
        if (listener == null) {
            return;
        }
        if (mFdListeners == null) {
            mFdListeners = new java.util.ArrayList<>();
        }
        if (!mFdListeners.contains(listener)) {
            mFdListeners.add(listener);
        }
    }

    public void removeOnFileDescriptorEventListener(OnFileDescriptorEventListener listener) {
        if (mFdListeners != null && listener != null) {
            mFdListeners.remove(listener);
        }
    }

    public void removeOnFileDescriptorEventListener(java.io.FileDescriptor fd) {
        // 兼容旧签名：移除所有监听者。
        if (mFdListeners != null) {
            mFdListeners.clear();
        }
    }
}
