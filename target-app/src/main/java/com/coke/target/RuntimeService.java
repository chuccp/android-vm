package com.coke.target;

import android.app.Service;
import android.content.Intent;
import android.os.IBinder;

import java.lang.reflect.Method;

public final class RuntimeService extends Service {
    static volatile int createCount;
    static volatile int destroyCount;
    static volatile int latestStartCount;
    static volatile int latestStartId;
    static volatile int lastResult;
    private static RuntimeService latest;
    private int startCount;

    @Override
    public void onCreate() {
        super.onCreate();
        createCount++;
        startCount = 0;
        latest = this;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        startCount++;
        int result = TargetEntry.serviceResult(startCount);
        latestStartCount = startCount;
        latestStartId = startId;
        lastResult = result;
        return result;
    }

    @Override
    public void onDestroy() {
        destroyCount++;
        startCount = 0;
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    static boolean isForegroundForTest() {
        if (latest == null) return false;
        try {
            Method method = Service.class.getDeclaredMethod("isForeground");
            method.setAccessible(true);
            return (Boolean) method.invoke(latest);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("isForeground reflection", error);
        }
    }

    static void startForegroundForTest(int id) {
        if (latest == null) throw new AssertionError("service instance missing");
        latest.startForeground(id, null);
    }

    static void stopForegroundForTest(boolean removeNotification) {
        if (latest == null) throw new AssertionError("service instance missing");
        latest.stopForeground(removeNotification);
    }

    static boolean stopSelfResultForTest(int startId) {
        if (latest == null) throw new AssertionError("service instance missing");
        return latest.stopSelfResult(startId);
    }
}
