package android.content;

import android.os.Bundle;
import android.os.IBinder;

/** Minimal BroadcastReceiver runtime implementation. */
public abstract class BroadcastReceiver {
    private int resultCode;
    private String resultData;
    private Bundle resultExtras;
    private boolean ordered;
    private boolean initialSticky;

    public BroadcastReceiver() {
    }

    public abstract void onReceive(Context context, Intent intent);

    public final int getResultCode() {
        return resultCode;
    }

    public final String getResultData() {
        return resultData;
    }

    public final Bundle getResultExtras(boolean makeMap) {
        if (resultExtras == null && makeMap) resultExtras = new Bundle();
        return resultExtras;
    }

    public final void setResult(int code, String data, Bundle extras) {
        resultCode = code;
        resultData = data;
        resultExtras = extras;
    }

    public final void setResultCode(int code) {
        resultCode = code;
    }

    public final void setResultData(String data) {
        resultData = data;
    }

    public final void setResultExtras(Bundle extras) {
        resultExtras = extras;
    }

    public final boolean isOrderedBroadcast() {
        return ordered;
    }

    public final boolean isInitialStickyBroadcast() {
        return initialSticky;
    }

    public final void setOrderedHint(boolean isOrdered) {
        ordered = isOrdered;
    }

    public final void setDebugUnregister(boolean debug) {
    }

    public final void abortBroadcast() {
    }

    public final PendingResult goAsync() {
        return new PendingResult();
    }

    public IBinder peekService(Context myContext, Intent service) {
        return null;
    }

    public static class PendingResult {
        public PendingResult() {
        }

        public final void finish() {
        }
    }
}
