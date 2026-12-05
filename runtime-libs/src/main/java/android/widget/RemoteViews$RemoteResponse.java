package android.widget;

import android.app.PendingIntent;
import android.content.Intent;

import java.util.HashMap;
import java.util.Map;

public class RemoteViews$RemoteResponse {
    final Map<Integer, String> sharedElements = new HashMap<Integer, String>();
    final Intent fillInIntent;
    final PendingIntent pendingIntent;

    public RemoteViews$RemoteResponse() {
        this(null, null);
    }
    private RemoteViews$RemoteResponse(Intent fillInIntent, PendingIntent pendingIntent) {
        this.fillInIntent = fillInIntent;
        this.pendingIntent = pendingIntent;
    }
    public RemoteViews$RemoteResponse addSharedElement(int viewId, String name) {
        sharedElements.put(viewId, name);
        return this;
    }
    public static RemoteViews$RemoteResponse fromFillInIntent(Intent fillInIntent) {
        return new RemoteViews$RemoteResponse(fillInIntent, null);
    }
    public static RemoteViews$RemoteResponse fromPendingIntent(PendingIntent pendingIntent) {
        return new RemoteViews$RemoteResponse(null, pendingIntent);
    }
}
