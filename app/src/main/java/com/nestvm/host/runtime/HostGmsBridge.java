package com.nestvm.host.runtime;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.IBinder;
import android.os.Parcel;
import android.util.Log;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/**
 * Host-side Google Play services advertising ID bridge.
 *
 * <p>The guest VM has no GMS package installed, so guest apps that read OAID through
 * {@code AdvertisingIdClient} / {@code IAdvertisingIdService} see the host's real
 * advertising ID service instead of a fabricated value. The host binds the GMS
 * {@code AdvertisingIdService} once and publishes the result in the host value
 * snapshot consumed by the generic binder bridge.</p>
 */
public final class HostGmsBridge {
    private static final String TAG = "NestVmGmsBridge";
    private static final String GMS_PACKAGE = "com.google.android.gms";
    private static final String GMS_ACTION = "com.google.android.gms.ads.identifier.service.START";
    private static final String AD_ID_DESCRIPTOR =
            "com.google.android.gms.ads.identifier.internal.IAdvertisingIdService";
    private static final int TRANSACTION_GET_ID = 1;
    private static final int TRANSACTION_IS_LIMIT_AD_TRACKING_ENABLED = 2;

    private static final Object LOCK = new Object();
    private static Thread worker;
    private static volatile CountDownLatch settleLatch;
    private static volatile String advertisingId;
    private static volatile boolean limitAdTracking;
    private static volatile boolean serviceAvailable;

    private HostGmsBridge() {
    }

    public static boolean isReady() {
        return serviceAvailable && advertisingId != null && !advertisingId.isEmpty();
    }

    public static String getAdvertisingId() {
        return advertisingId;
    }

    public static boolean isLimitAdTrackingEnabled() {
        return limitAdTracking;
    }

    public static void prefetch(Context context) {
        final Context app = context.getApplicationContext();
        synchronized (LOCK) {
            if (worker != null || isReady()) return;
            settleLatch = new CountDownLatch(1);
            worker = new Thread(() -> {
                try {
                    fetch(app);
                } finally {
                    CountDownLatch latch = settleLatch;
                    if (latch != null) latch.countDown();
                }
            }, "nestvm-gms-adid");
            worker.setDaemon(true);
            worker.start();
        }
    }

    public static boolean awaitReady(long timeoutMs) {
        long deadline = System.currentTimeMillis() + timeoutMs;
        while (true) {
            if (isReady()) return true;
            long remaining = deadline - System.currentTimeMillis();
            if (remaining <= 0) return false;
            CountDownLatch latch = settleLatch;
            if (latch == null) {
                sleepQuietly(20);
                continue;
            }
            try {
                if (latch.await(Math.min(remaining, 200), TimeUnit.MILLISECONDS)) return isReady();
            } catch (InterruptedException ignored) {
                Thread.currentThread().interrupt();
                return isReady();
            }
        }
    }

    private static void fetch(Context context) {
        for (int attempt = 1; attempt <= 6; attempt++) {
            GmsConnection connection = bindAdvertisingService(context);
            if (connection == null) {
                Log.w(TAG, "GMS advertising service bind failed attempt=" + attempt);
                sleepQuietly(500);
                continue;
            }
            boolean ready = false;
            try {
                String id = transactGetId(connection.binder);
                boolean limit = transactIsLimitTracking(connection.binder);
                if (id != null && !id.isEmpty() && !isZeroId(id)) {
                    advertisingId = id;
                    limitAdTracking = limit;
                    serviceAvailable = true;
                    ready = true;
                    Log.i(TAG, "GMS advertising id ready len=" + id.length());
                } else {
                    Log.w(TAG, "GMS advertising id unavailable attempt=" + attempt
                            + " empty=" + (id == null || id.isEmpty())
                            + " zero=" + (id != null && isZeroId(id)));
                }
            } catch (Throwable error) {
                Log.w(TAG, "GMS advertising service query failed attempt=" + attempt, error);
            } finally {
                connection.close();
            }
            if (ready) {
                return;
            }
            sleepQuietly(500);
        }
        synchronized (LOCK) {
            worker = null;
        }
    }

    private static boolean isZeroId(String id) {
        for (int i = 0; i < id.length(); i++) {
            char c = id.charAt(i);
            if (c != '0' && c != '-') return false;
        }
        return true;
    }

    private static void sleepQuietly(long millis) {
        try {
            Thread.sleep(millis);
        } catch (InterruptedException ignored) {
            Thread.currentThread().interrupt();
        }
    }

    private static final class GmsConnection {
        final Context context;
        final ServiceConnection serviceConnection;
        IBinder binder;

        GmsConnection(Context context, ServiceConnection serviceConnection) {
            this.context = context;
            this.serviceConnection = serviceConnection;
        }

        void close() {
            try {
                context.unbindService(serviceConnection);
            } catch (Throwable ignored) {
            }
        }
    }

    private static GmsConnection bindAdvertisingService(Context context) {
        final CountDownLatch latch = new CountDownLatch(1);
        final IBinder[] holder = new IBinder[1];
        ServiceConnection serviceConnection = new ServiceConnection() {
            @Override
            public void onServiceConnected(ComponentName name, IBinder service) {
                holder[0] = service;
                latch.countDown();
            }

            @Override
            public void onServiceDisconnected(ComponentName name) {
            }
        };
        boolean bound = false;
        try {
            Intent intent = new Intent(GMS_ACTION);
            intent.setPackage(GMS_PACKAGE);
            bound = context.bindService(intent, serviceConnection, Context.BIND_AUTO_CREATE);
            if (!bound) return null;
            if (!latch.await(5, TimeUnit.SECONDS)) {
                Log.w(TAG, "GMS advertising service connect timeout");
                try {
                    context.unbindService(serviceConnection);
                } catch (Throwable ignored) {
                }
                return null;
            }
            GmsConnection result = new GmsConnection(context, serviceConnection);
            result.binder = holder[0];
            return result;
        } catch (Throwable error) {
            Log.w(TAG, "GMS advertising service bind error", error);
            if (bound) {
                try {
                    context.unbindService(serviceConnection);
                } catch (Throwable ignored) {
                }
            }
            return null;
        }
    }

    private static String transactGetId(IBinder binder) {
        Parcel data = Parcel.obtain();
        Parcel reply = Parcel.obtain();
        try {
            data.writeInterfaceToken(AD_ID_DESCRIPTOR);
            if (!binder.transact(TRANSACTION_GET_ID, data, reply, 0)) {
                Log.w(TAG, "GMS getId transact returned false");
                return null;
            }
            reply.readException();
            return reply.readString();
        } catch (Throwable error) {
            Log.w(TAG, "GMS getId transact failed", error);
            return null;
        } finally {
            data.recycle();
            reply.recycle();
        }
    }

    private static boolean transactIsLimitTracking(IBinder binder) {
        Parcel data = Parcel.obtain();
        Parcel reply = Parcel.obtain();
        try {
            data.writeInterfaceToken(AD_ID_DESCRIPTOR);
            data.writeInt(1);
            if (!binder.transact(TRANSACTION_IS_LIMIT_AD_TRACKING_ENABLED, data, reply, 0)) {
                return false;
            }
            reply.readException();
            return reply.readInt() != 0;
        } catch (Throwable error) {
            Log.w(TAG, "GMS isLimitAdTracking transact failed", error);
            return false;
        } finally {
            data.recycle();
            reply.recycle();
        }
    }
}
