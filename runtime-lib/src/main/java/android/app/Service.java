package android.app;

import android.content.Context;
import android.content.Intent;
import android.os.IBinder;

/**
 * Guest 侧 android.app.Service（lib owner，最小面）。
 *
 * <p>生命周期与绑定面；系统服务获取走 Context。直跑线夹具会反射/加载它，
 * 缺类会让整条线以 ClassNotFoundException 中断。
 */
public abstract class Service extends Context {

    public static final int START_STICKY = 1;
    public static final int START_NOT_STICKY = 2;
    public static final int START_REDELIVER_INTENT = 3;
    public static final int START_STICKY_COMPATIBILITY = 0;

    public Service() {
        super();
    }

    private Application mApplication;

    /**
     * AOSP 签名：()Landroid/app/Application;（协变返回）。
     * attach 前 fallback 到当前进程 Application 单例。
     */
    public final Application getApplication() {
        if (mApplication == null) {
            Context app = getApplicationContext();
            if (app instanceof Application) {
                mApplication = (Application) app;
            }
        }
        return mApplication;
    }

    public void onCreate() {
    }

    public void onDestroy() {
    }

    public void onConfigurationChanged(android.content.res.Configuration newConfig) {
    }

    public void onLowMemory() {
    }

    public void onTrimMemory(int level) {
    }

    public abstract IBinder onBind(Intent intent);

    public boolean onUnbind(Intent intent) {
        return false;
    }

    public void onRebind(Intent intent) {
    }

    public void onTaskRemoved(Intent rootIntent) {
    }

    public int onStartCommand(Intent intent, int flags, int startId) {
        return START_STICKY;
    }

    public final void stopSelf() {
        VmService.stopSelf(this);
    }

    public final void stopSelf(int startId) {
        VmService.stopSelf(this, startId);
    }

    public final boolean stopSelfResult(int startId) {
        return VmService.stopSelfResult(this, startId);
    }

    public final void startForeground(int id, Notification notification) {
        VmService.startForeground(this, id, notification);
    }

    public final void stopForeground(boolean removeNotification) {
        VmService.stopForeground(this, removeNotification ? 1 : 0);
    }

    public final void stopForeground(int flags) {
        VmService.stopForeground(this, flags);
    }

    public final boolean isForeground() {
        return VmService.isForeground(this);
    }
}
