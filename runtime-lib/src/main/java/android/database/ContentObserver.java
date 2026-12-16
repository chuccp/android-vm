package android.database;

import android.net.Uri;
import android.os.Handler;

/** Minimal ContentObserver runtime implementation. */
public abstract class ContentObserver {
    private final Handler handler;

    public ContentObserver(Handler handler) {
        this.handler = handler;
    }

    public boolean deliverSelfNotifications() {
        return false;
    }

    public void onChange(boolean selfChange) {
    }

    public void onChange(boolean selfChange, Uri uri) {
        onChange(selfChange);
    }

    public void onChange(boolean selfChange, Uri uri, int flags) {
        onChange(selfChange, uri);
    }

    @Deprecated
    public final void dispatchChange(boolean selfChange) {
        dispatchChange(selfChange, null);
    }

    public final void dispatchChange(boolean selfChange, Uri uri, int flags) {
        if (handler == null) {
            onChange(selfChange, uri, flags);
        } else {
            handler.post(new Runnable() {
                @Override
                public void run() {
                    onChange(selfChange, uri, flags);
                }
            });
        }
    }

    public final void dispatchChange(boolean selfChange, Uri uri) {
        dispatchChange(selfChange, uri, 0);
    }
}
