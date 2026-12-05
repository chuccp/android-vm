package android.widget;

import android.app.Service;
import android.content.Intent;
import android.os.Binder;
import android.os.IBinder;

/** Service boundary for collection RemoteViews factories. */
public abstract class RemoteViewsService extends Service {
    public interface RemoteViewsFactory {
        void onCreate();
        void onDataSetChanged();
        void onDestroy();
        int getCount();
        RemoteViews getViewAt(int position);
        RemoteViews getLoadingView();
        int getViewTypeCount();
        long getItemId(int position);
        boolean hasStableIds();
    }

    private final IBinder mBinder = new Binder();

    @Override public IBinder onBind(Intent intent) { return mBinder; }
    public abstract RemoteViewsFactory onGetViewFactory(Intent intent);
}
