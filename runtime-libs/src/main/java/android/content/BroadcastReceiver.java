package android.content;

/** Receiver base with the ordered-broadcast result state. */
public abstract class BroadcastReceiver {
    private boolean mAbortBroadcast;
    private int mResultCode;
    private String mResultData;

    public BroadcastReceiver() {
    }

    public abstract void onReceive(Context context, Intent intent);

    public final void abortBroadcast() {
        mAbortBroadcast = true;
    }

    public final boolean getAbortBroadcast() {
        return mAbortBroadcast;
    }

    public final void clearAbortBroadcast() {
        mAbortBroadcast = false;
    }

    public final int getResultCode() {
        return mResultCode;
    }

    public final void setResultCode(int code) {
        mResultCode = code;
    }

    public final String getResultData() {
        return mResultData;
    }

    public final void setResultData(String data) {
        mResultData = data;
    }
}
