package android.net.nsd;

/**
 * Guest 侧 android.net.nsd.NsdManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class NsdManager {

    public static final java.lang.String ACTION_NSD_STATE_CHANGED = "android.net.nsd.STATE_CHANGED";
    public static final java.lang.String EXTRA_NSD_STATE = "nsd_state";
    public static final int FAILURE_ALREADY_ACTIVE = 3;
    public static final int FAILURE_BAD_PARAMETERS = 6;
    public static final int FAILURE_INTERNAL_ERROR = 0;
    public static final int FAILURE_MAX_LIMIT = 4;
    public static final int FAILURE_OPERATION_NOT_RUNNING = 5;
    public static final int NSD_STATE_DISABLED = 1;
    public static final int NSD_STATE_ENABLED = 2;
    public static final int PROTOCOL_DNS_SD = 1;

    public NsdManager() {
    }

    public void registerService(android.net.nsd.NsdServiceInfo a0, int a1, android.net.nsd.NsdManager.RegistrationListener a2) {
    }

    public void registerService(android.net.nsd.NsdServiceInfo a0, int a1, java.util.concurrent.Executor a2, android.net.nsd.NsdManager.RegistrationListener a3) {
    }

    public void unregisterService(android.net.nsd.NsdManager.RegistrationListener a0) {
    }

    public void discoverServices(java.lang.String a0, int a1, android.net.nsd.NsdManager.DiscoveryListener a2) {
    }

    public void discoverServices(java.lang.String a0, int a1, android.net.Network a2, java.util.concurrent.Executor a3, android.net.nsd.NsdManager.DiscoveryListener a4) {
    }

    public void discoverServices(android.net.nsd.DiscoveryRequest a0, java.util.concurrent.Executor a1, android.net.nsd.NsdManager.DiscoveryListener a2) {
    }

    public void discoverServices(java.lang.String a0, int a1, android.net.NetworkRequest a2, java.util.concurrent.Executor a3, android.net.nsd.NsdManager.DiscoveryListener a4) {
    }

    public void stopServiceDiscovery(android.net.nsd.NsdManager.DiscoveryListener a0) {
    }

    public void resolveService(android.net.nsd.NsdServiceInfo a0, android.net.nsd.NsdManager.ResolveListener a1) {
    }

    public void resolveService(android.net.nsd.NsdServiceInfo a0, java.util.concurrent.Executor a1, android.net.nsd.NsdManager.ResolveListener a2) {
    }

    public void stopServiceResolution(android.net.nsd.NsdManager.ResolveListener a0) {
    }

    public void registerServiceInfoCallback(android.net.nsd.NsdServiceInfo a0, java.util.concurrent.Executor a1, android.net.nsd.NsdManager.ServiceInfoCallback a2) {
    }

    public void unregisterServiceInfoCallback(android.net.nsd.NsdManager.ServiceInfoCallback a0) {
    }

    public interface DiscoveryListener {

        default void onStartDiscoveryFailed(java.lang.String a0, int a1) {
        }

        default void onStopDiscoveryFailed(java.lang.String a0, int a1) {
        }

        default void onDiscoveryStarted(java.lang.String a0) {
        }

        default void onDiscoveryStopped(java.lang.String a0) {
        }

        default void onServiceFound(android.net.nsd.NsdServiceInfo a0) {
        }

        default void onServiceLost(android.net.nsd.NsdServiceInfo a0) {
        }
    }

    public interface RegistrationListener {

        default void onRegistrationFailed(android.net.nsd.NsdServiceInfo a0, int a1) {
        }

        default void onUnregistrationFailed(android.net.nsd.NsdServiceInfo a0, int a1) {
        }

        default void onServiceRegistered(android.net.nsd.NsdServiceInfo a0) {
        }

        default void onServiceUnregistered(android.net.nsd.NsdServiceInfo a0) {
        }
    }

    public interface ResolveListener {

        default void onResolveFailed(android.net.nsd.NsdServiceInfo a0, int a1) {
        }

        default void onServiceResolved(android.net.nsd.NsdServiceInfo a0) {
        }

        default void onResolutionStopped(android.net.nsd.NsdServiceInfo a0) {
        }

        default void onStopResolutionFailed(android.net.nsd.NsdServiceInfo a0, int a1) {
        }
    }

    public interface ServiceInfoCallback {

        default void onServiceInfoCallbackRegistrationFailed(int a0) {
        }

        default void onServiceUpdated(android.net.nsd.NsdServiceInfo a0) {
        }

        default void onServiceLost() {
        }

        default void onServiceInfoCallbackUnregistered() {
        }
    }
}
