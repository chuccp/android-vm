package android.app;

import android.content.Intent;
import android.os.IBinder;

public abstract class IntentService extends Service {
    private volatile boolean mRedelivery;
    private String mName;

    public IntentService(String name) {
        super();
        mName = name;
    }

    public void setIntentRedelivery(boolean enabled) {
        mRedelivery = enabled;
    }

    @Override
    public void onCreate() {
        super.onCreate();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        final Intent work = intent;
        final int id = startId;
        Thread worker = new Thread(mName == null ? "IntentService" : mName) {
            @Override
            public void run() {
                try {
                    onHandleIntent(work);
                } finally {
                    stopSelf(id);
                }
            }
        };
        worker.start();
        return mRedelivery ? START_REDELIVER_INTENT : START_NOT_STICKY;
    }

    @Override
    public void onDestroy() {
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    protected abstract void onHandleIntent(Intent intent);
}
