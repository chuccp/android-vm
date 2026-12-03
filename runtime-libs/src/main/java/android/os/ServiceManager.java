package android.os;

/**
 * In-process service registry used by the guest framework.
 *
 * <p>The VM has no host binder service or system_server process. Services that
 * belong to the guest framework are exposed through a local IBinder so the
 * normal Stub.asInterface path remains observable to applications.
 */
public final class ServiceManager {
    private static final String PACKAGE_SERVICE = "package";
    private static final IBinder PACKAGE_MANAGER =
            new android.content.pm.IPackageManager.PackageManagerService();

    private ServiceManager() {
    }

    public static IBinder getService(String name) {
        return PACKAGE_SERVICE.equals(name) ? PACKAGE_MANAGER : null;
    }
}
