package android.os;

/**
 * A message carrying a Handler target and optional callback. Reuse follows the
 * Android pool contract: recycled messages stay marked in-use until obtained.
 */
public final class Message {
    public int what;
    public int arg1;
    public int arg2;
    public Object obj;
    public Messenger replyTo;

    Handler target;
    Runnable callback;
    long when;
    Message next;
    Bundle data;

    private static final int FLAG_IN_USE = 1;
    private static final int FLAG_ASYNCHRONOUS = 1 << 1;
    private static final int FLAG_REMOVED = 1 << 2;
    private static final int MAX_POOL_SIZE = 50;

    private int flags;
    private static Message sPool;
    private static int sPoolSize;

    public Message() {
    }

    public static Message obtain() {
        synchronized (Message.class) {
            Message message = sPool;
            if (message == null) return new Message();
            sPool = message.next;
            sPoolSize--;
            message.next = null;
            message.flags = 0;
            return message;
        }
    }

    public static Message obtain(Message source) {
        Message message = obtain();
        message.what = source.what;
        message.arg1 = source.arg1;
        message.arg2 = source.arg2;
        message.obj = source.obj;
        message.replyTo = source.replyTo;
        message.target = source.target;
        message.callback = source.callback;
        message.flags = source.flags & ~(FLAG_IN_USE | FLAG_REMOVED);
        message.data = source.data == null ? null : new Bundle(source.data);
        return message;
    }

    public static Message obtain(Handler handler) {
        Message message = obtain();
        message.target = handler;
        return message;
    }

    public static Message obtain(Handler handler, Runnable callback) {
        Message message = obtain(handler);
        message.callback = callback;
        return message;
    }

    public static Message obtain(Handler handler, int what) {
        Message message = obtain(handler);
        message.what = what;
        return message;
    }

    public static Message obtain(Handler handler, int what, Object obj) {
        Message message = obtain(handler, what);
        message.obj = obj;
        return message;
    }

    public static Message obtain(Handler handler, int what, int arg1, int arg2) {
        Message message = obtain(handler, what);
        message.arg1 = arg1;
        message.arg2 = arg2;
        return message;
    }

    public static Message obtain(Handler handler, int what, int arg1, int arg2, Object obj) {
        Message message = obtain(handler, what, arg1, arg2);
        message.obj = obj;
        return message;
    }

    public void recycle() {
        if (isInUse()) {
            throw new IllegalStateException(
                    "This message cannot be recycled because it is still in use.");
        }
        recycleUnchecked();
    }

    void recycleUnchecked() {
        what = 0;
        arg1 = 0;
        arg2 = 0;
        obj = null;
        replyTo = null;
        target = null;
        callback = null;
        when = 0;
        data = null;
        flags = FLAG_IN_USE;
        synchronized (Message.class) {
            if (sPoolSize < MAX_POOL_SIZE) {
                next = sPool;
                sPool = this;
                sPoolSize++;
            } else {
                next = null;
            }
        }
    }

    public void copyFrom(Message source) {
        what = source.what;
        arg1 = source.arg1;
        arg2 = source.arg2;
        obj = source.obj;
        replyTo = source.replyTo;
        flags = source.flags & ~(FLAG_IN_USE | FLAG_REMOVED);
        data = source.data == null ? null : new Bundle(source.data);
    }

    public void sendToTarget() {
        if (target == null) throw new NullPointerException("sendToTarget: msg.target == null");
        target.sendMessage(this);
    }

    public Handler getTarget() {
        return target;
    }

    public void setTarget(Handler target) {
        this.target = target;
    }

    public Message nextForDebug() { return next; }

    public long getWhen() {
        return when;
    }

    public Runnable getCallback() {
        return callback;
    }

    public boolean isAsynchronous() {
        return (flags & FLAG_ASYNCHRONOUS) != 0;
    }

    public void setAsynchronous(boolean async) {
        if (async) {
            flags |= FLAG_ASYNCHRONOUS;
        } else {
            flags &= ~FLAG_ASYNCHRONOUS;
        }
    }

    public Bundle getData() {
        if (data == null) data = new Bundle();
        return data;
    }

    public Bundle peekData() {
        return data;
    }

    public void setData(Bundle data) {
        this.data = data;
    }

    void markInUse() {
        flags |= FLAG_IN_USE;
    }

    boolean isInUse() {
        return (flags & FLAG_IN_USE) != 0;
    }

    @Override
    public String toString() {
        return "Message{what=" + what + ", arg1=" + arg1 + ", arg2=" + arg2
                + ", when=" + when + "}";
    }
}
