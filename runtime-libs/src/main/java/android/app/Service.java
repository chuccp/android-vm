package android.app;

import android.content.ContextWrapper;
import android.content.Intent;
import android.content.res.Configuration;
import android.os.IBinder;

/** Public Service lifecycle and foreground API. Runtime records stay native. */
public abstract class Service extends ContextWrapper {
    public Service() {
        super(null);
    }

    public void onCreate() {
    }

    public int onStartCommand(Intent intent, int flags, int startId) {
        return 0;
    }

    public IBinder onBind(Intent intent) {
        return null;
    }

    public boolean onUnbind(Intent intent) {
        return false;
    }

    public void onRebind(Intent intent) {
    }

    public void onDestroy() {
    }

    public void onConfigurationChanged(Configuration newConfig) {
    }

    public void onLowMemory() {
    }

    public void onTrimMemory(int level) {
    }

    public void onTaskRemoved(Intent rootIntent) {
    }

    public final Application getApplication() {
        return null;
    }

    public final void stopSelf() {
        VmService.stopSelf(this);
    }

    public final void stopSelf(int startId) {
        VmService.stopSelf(this);
    }

    public final boolean stopSelfResult(int startId) {
        return VmService.stopSelfResult(this);
    }

    public final void startForeground(int id, android.app.Notification notification) {
        VmService.startForeground(this, id, notification);
    }

    public final void startForeground(int id, android.app.Notification notification,
                                      int foregroundServiceType) {
        startForeground(id, notification);
    }

    public final void stopForeground(boolean removeNotification) {
        VmService.stopForeground(this);
    }

    public final void stopForeground(int flags) {
        VmService.stopForeground(this);
    }

    public final boolean isForeground() {
        return VmService.isForeground(this);
    }
}
