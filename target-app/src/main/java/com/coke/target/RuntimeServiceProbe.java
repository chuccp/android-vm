package com.coke.target;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;

final class RuntimeServiceProbe {
    private RuntimeServiceProbe() {}

    static void run(Context context) {
        RuntimeCompletionProbe.check("service.start", () -> {
            Intent intent = serviceIntent();
            context.stopService(intent);
            int createBefore = RuntimeService.createCount;
            ComponentName started = context.startService(intent);
            int firstStartId = RuntimeService.latestStartId;
            ComponentName restarted = context.startService(intent);
            if (started == null || restarted == null) throw new AssertionError("component");
            RuntimeCompletionProbe.expect(RuntimeService.latestStartCount, 2);
            RuntimeCompletionProbe.expect(RuntimeService.createCount, createBefore + 1);
            RuntimeCompletionProbe.expect(firstStartId, 1);
            RuntimeCompletionProbe.expect(RuntimeService.latestStartId, 2);
            RuntimeCompletionProbe.expect(RuntimeService.lastResult, 1);
        });
        RuntimeCompletionProbe.check("service.bind", () -> {
            RuntimeBindingFixture binding = new RuntimeBindingFixture();
            if (!binding.connect(context)) throw new AssertionError("bindService false");
            try {
                int status = binding.testStatus();
                if ((status & 0x10000) == 0 || ((status >> 8) & 0xff) != 77) {
                    throw new AssertionError("binder status=" + status);
                }
            } finally {
                binding.disconnect(context);
            }
        });
        RuntimeCompletionProbe.check("service.unbind", () -> {
            RuntimeBindingFixture binding = new RuntimeBindingFixture();
            if (!binding.connect(context)) throw new AssertionError("bindService false");
            if ((binding.testStatus() & 16) == 0) {
                throw new AssertionError("onRebind not observed");
            }
            binding.disconnect(context);
            Thread.sleep(20L);
            if ((RuntimeBoundService.events & 4) == 0) {
                throw new AssertionError("onUnbind not observed");
            }
        });
        RuntimeCompletionProbe.check("service.stopSelf", () -> {
            if (context.startService(serviceIntent()) == null) {
                throw new AssertionError("startService false");
            }
            int destroyBefore = RuntimeService.destroyCount;
            int lastStartId = RuntimeService.latestStartId;
            if (RuntimeService.stopSelfResultForTest(lastStartId - 1)) {
                throw new AssertionError("stale stopSelfResult accepted");
            }
            if (RuntimeService.destroyCount != destroyBefore) {
                throw new AssertionError("stale startId destroyed service");
            }
            if (!RuntimeService.stopSelfResultForTest(lastStartId)) {
                throw new AssertionError("latest stopSelfResult rejected");
            }
            if (RuntimeService.destroyCount != destroyBefore + 1) {
                throw new AssertionError("stopSelfResult did not destroy once");
            }
        });
        RuntimeCompletionProbe.check("service.stop", () -> {
            if (context.startService(serviceIntent()) == null) {
                throw new AssertionError("startService false");
            }
            int before = RuntimeService.destroyCount;
            if (!context.stopService(serviceIntent())) {
                throw new AssertionError("stopService false");
            }
            Thread.sleep(20L);
            if (RuntimeService.destroyCount <= before) {
                throw new AssertionError("onDestroy not observed");
            }
            if (context.stopService(serviceIntent())) {
                throw new AssertionError("stopped service reported running");
            }
        });
        RuntimeCompletionProbe.check("service.foreground", () -> {
            if (context.startService(serviceIntent()) == null) {
                throw new AssertionError("startService false");
            }
            if (RuntimeService.isForegroundForTest()) {
                throw new AssertionError("foreground before startForeground");
            }
            RuntimeService.startForegroundForTest(7);
            if (!RuntimeService.isForegroundForTest()) {
                throw new AssertionError("foreground state not recorded");
            }
            RuntimeService.stopForegroundForTest(true);
            if (RuntimeService.isForegroundForTest()) {
                throw new AssertionError("foreground state not cleared");
            }
            if (!context.stopService(serviceIntent())) {
                throw new AssertionError("foreground service stop failed");
            }
        });
    }

    private static Intent serviceIntent() {
        Intent intent = new Intent();
        intent.setClassName("com.coke.target", "com.coke.target.RuntimeService");
        return intent;
    }
}
