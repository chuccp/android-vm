package android.content.pm;

import android.app.Application;
import android.os.Binder;
import android.os.IBinder;
import android.os.IInterface;
import android.os.RemoteException;

/**
 * Guest implementation of the package-manager system-service interface.
 *
 * <p>Queries delegate to the active guest Application's PackageManager. This
 * keeps the raw binder path and the public PackageManager path on the same
 * package identity and UID.
 */
public interface IPackageManager extends IInterface {
    String DESCRIPTOR = "android.content.pm.IPackageManager";

    PackageInfo getPackageInfo(String packageName, long flags, int userId)
            throws RemoteException;

    int getPackageUid(String packageName, long flags, int userId) throws RemoteException;

    String[] getPackagesForUid(int uid) throws RemoteException;

    String getNameForUid(int uid) throws RemoteException;

    abstract class Stub extends Binder implements IPackageManager {
        protected Stub() {
            attachInterface(this, DESCRIPTOR);
        }

        public static IPackageManager asInterface(IBinder binder) {
            if (binder == null) return null;
            IInterface local = binder.queryLocalInterface(DESCRIPTOR);
            if (local instanceof IPackageManager) return (IPackageManager) local;
            return new Proxy(binder);
        }
    }

    final class Proxy implements IPackageManager {
        private final IBinder remote;

        Proxy(IBinder remote) {
            this.remote = remote;
        }

        @Override
        public IBinder asBinder() {
            return remote;
        }

        @Override
        public PackageInfo getPackageInfo(String packageName, long flags, int userId)
                throws RemoteException {
            throw new RemoteException("IPackageManager proxy requires Parcel transport");
        }

        @Override
        public int getPackageUid(String packageName, long flags, int userId)
                throws RemoteException {
            throw new RemoteException("IPackageManager proxy requires Parcel transport");
        }

        @Override
        public String[] getPackagesForUid(int uid) throws RemoteException {
            throw new RemoteException("IPackageManager proxy requires Parcel transport");
        }

        @Override
        public String getNameForUid(int uid) throws RemoteException {
            throw new RemoteException("IPackageManager proxy requires Parcel transport");
        }
    }

    final class PackageManagerService extends Stub {
        private static PackageManager packageManager() {
            try {
                Object application = Class.forName("android.app.ActivityThread")
                        .getMethod("currentApplication")
                        .invoke(null);
                if (application instanceof Application) {
                    return ((Application) application).getPackageManager();
                }
            } catch (ReflectiveOperationException error) {
                throw new IllegalStateException("guest Application is not attached", error);
            }
            throw new IllegalStateException("guest Application is not attached");
        }

        @Override
        public PackageInfo getPackageInfo(String packageName, long flags, int userId) {
            return packageManager().getPackageInfo(packageName, 0);
        }

        @Override
        public int getPackageUid(String packageName, long flags, int userId) {
            return packageManager().getPackageUid(packageName, 0);
        }

        @Override
        public String[] getPackagesForUid(int uid) {
            return packageManager().getPackagesForUid(uid);
        }

        @Override
        public String getNameForUid(int uid) {
            String[] packages = getPackagesForUid(uid);
            return packages == null || packages.length == 0 ? null : packages[0];
        }
    }
}
