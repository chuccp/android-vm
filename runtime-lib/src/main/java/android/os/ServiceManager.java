package android.os;

/** Minimal ServiceManager surface for package-service identity queries. */
public final class ServiceManager {
    private static final IBinder PACKAGE_SERVICE = new ServiceBinder();

    private ServiceManager() {
    }

    public static IBinder getService(String name) {
        if ("package".equals(name)) return PACKAGE_SERVICE;
        return null;
    }

    public static IBinder checkService(String name) {
        return getService(name);
    }

    private static final class ServiceBinder extends Binder {
        @Override
        public String getInterfaceDescriptor() {
            return "android.content.pm.IPackageManager";
        }
    }
}
