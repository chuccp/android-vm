package com.nestvm.host.mcp;

import android.app.Service;
import android.content.Intent;
import android.os.IBinder;

public final class McpServerService extends Service {
    @Override
    public void onCreate() {
        super.onCreate();
        McpHttpServer.start(this);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        McpHttpServer.start(this);
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        McpHttpServer.stop();
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
