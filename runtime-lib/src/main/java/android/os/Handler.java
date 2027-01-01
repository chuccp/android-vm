package android.os;

/** Message target for one Looper. Queue ownership and dispatch are Java-side. */
public class Handler {
    public interface Callback {
        boolean handleMessage(Message message);
    }

    final Looper mLooper;
    final MessageQueue mQueue;
    final Callback mCallback;

    public Handler() {
        this(null, false);
    }

    public Handler(Callback callback) {
        this(callback, false);
    }

    public Handler(Looper looper) {
        this(looper, null);
    }

    public Handler(Looper looper, Callback callback) {
        if (looper == null) {
            throw new NullPointerException("looper == null");
        }
        mLooper = looper;
        mQueue = looper.mQueue;
        mCallback = callback;
    }

    private Handler(Callback callback, boolean async) {
        Looper looper = Looper.myLooper();
        if (looper == null) {
            throw new RuntimeException(
                    "Can't create handler inside thread that has not called Looper.prepare()");
        }
        mLooper = looper;
        mQueue = looper.mQueue;
        mCallback = callback;
    }

    public static Handler createAsync(Looper looper) {
        return new Handler(looper);
    }

    public static Handler createAsync(Looper looper, Callback callback) {
        return new Handler(looper, callback);
    }

    public final Message obtainMessage() {
        return Message.obtain(this);
    }

    public final Message obtainMessage(int what) {
        return Message.obtain(this, what);
    }

    public final Message obtainMessage(int what, Object obj) {
        return Message.obtain(this, what, obj);
    }

    public final Message obtainMessage(int what, int arg1, int arg2) {
        return Message.obtain(this, what, arg1, arg2);
    }

    public final Message obtainMessage(int what, int arg1, Object obj) {
        Message message = Message.obtain(this, what);
        message.arg1 = arg1;
        message.obj = obj;
        return message;
    }

    public final Message obtainMessage(int what, int arg1, int arg2, Object obj) {
        return Message.obtain(this, what, arg1, arg2, obj);
    }

    public final boolean post(Runnable callback) {
        if (callback != null) {
            String cn = callback.getClass().getName();
            if (cn.startsWith("kotlinx.coroutines") || cn.startsWith("No1.") ||
                    cn.startsWith("androidx.lifecycle")) {
                android.util.Log.i("NestVmPostDbg", "post cb=" + cn);
            }
        }
        return enqueueMessage(Message.obtain(this, callback), SystemClock.uptimeMillis(), false);
    }

    public final boolean postAtTime(Runnable callback, long uptimeMillis) {
        return enqueueMessage(Message.obtain(this, callback), uptimeMillis, false);
    }

    public final boolean postAtTime(Runnable callback, Object token, long uptimeMillis) {
        Message message = Message.obtain(this, callback);
        message.obj = token;
        return enqueueMessage(message, uptimeMillis, false);
    }

    public final boolean postDelayed(Runnable callback, long delayMillis) {
        Message m = Message.obtain(this, callback);
        if (delayMillis >= 1000L && delayMillis <= 3000L) {
            m.arg2 = -7777;
            android.util.Log.i("NestVmDelayDbg", "postDelayed delay=" + delayMillis +
                    " cb=" + (callback == null ? "null" : callback.getClass().getName()));
        }
        return enqueueMessage(m, SystemClock.uptimeMillis() + delayMillis, false);
    }

    public final boolean postDelayed(Runnable callback, Object token, long delayMillis) {
        Message message = Message.obtain(this, callback);
        message.obj = token;
        return enqueueMessage(message, SystemClock.uptimeMillis() + delayMillis, false);
    }

    public final boolean postAtFrontOfQueue(Runnable callback) {
        return enqueueMessage(Message.obtain(this, callback), 0, true);
    }

    public final boolean sendMessage(Message message) {
        return enqueueMessage(message, SystemClock.uptimeMillis(), false);
    }

    public final boolean sendMessageDelayed(Message message, long delayMillis) {
        return enqueueMessage(message, SystemClock.uptimeMillis() + delayMillis, false);
    }

    public final boolean sendMessageAtTime(Message message, long uptimeMillis) {
        return enqueueMessage(message, uptimeMillis, false);
    }

    public final boolean sendMessageAtFrontOfQueue(Message message) {
        return enqueueMessage(message, 0, true);
    }

    public final boolean sendEmptyMessage(int what) {
        return sendEmptyMessageDelayed(what, 0);
    }

    public final boolean sendEmptyMessageDelayed(int what, long delayMillis) {
        Message message = Message.obtain(this);
        message.what = what;
        return enqueueMessage(message, SystemClock.uptimeMillis() + delayMillis, false);
    }

    public final boolean sendEmptyMessageAtTime(int what, long uptimeMillis) {
        Message message = Message.obtain(this);
        message.what = what;
        return enqueueMessage(message, uptimeMillis, false);
    }

    private boolean enqueueMessage(Message message, long uptimeMillis, boolean front) {
        if (message == null) throw new NullPointerException("message == null");
        message.target = this;
        return front ? mQueue.enqueueMessageFront(message) : mQueue.enqueueMessage(message, uptimeMillis);
    }

    public void handleMessage(Message message) {
    }

    public void dispatchMessage(Message message) {
        if (message.arg2 == -7777) {
            android.util.Log.i("NestVmDelayDbg", "dispatch delayed cb=" +
                    (message.callback == null ? "null" : message.callback.getClass().getName()));
        }
        if (message.callback != null) {
            message.callback.run();
            return;
        }
        if (mCallback != null && mCallback.handleMessage(message)) return;
        handleMessage(message);
    }

    public final Looper getLooper() {
        return mLooper;
    }

    public final void removeCallbacks(Runnable callback) {
        mQueue.removeMessages(this, callback, null, 0, false, false);
    }

    public final void removeCallbacks(Runnable callback, Object token) {
        mQueue.removeMessages(this, callback, token, 0, false, true);
    }

    public final void removeMessages(int what) {
        mQueue.removeMessages(this, null, null, what, true, false);
    }

    public final void removeMessages(int what, Object object) {
        mQueue.removeMessages(this, null, object, what, true, true);
    }

    public final void removeCallbacksAndMessages(Object token) {
        if (token == null) {
            mQueue.removeMessages(this, null, null, 0, false, false);
        } else {
            mQueue.removeMessages(this, null, token, 0, false, true);
        }
    }

    public final boolean hasMessages(int what) {
        return mQueue.hasMessages(this, what, null, false);
    }

    public final boolean hasMessages(int what, Object object) {
        return mQueue.hasMessages(this, what, object, true);
    }

    public final boolean hasCallbacks(Runnable callback) {
        return mQueue.hasCallbacks(this, callback);
    }
}
