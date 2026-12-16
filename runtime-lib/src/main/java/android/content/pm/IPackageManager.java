package android.content.pm;

import android.app.ActivityThread;
import android.content.pm.PackageManager.NameNotFoundException;
import android.os.Binder;
import android.os.IBinder;
import android.os.IInterface;
import android.os.Process;

/** Minimal IPackageManager surface used by raw Binder identity probes. */
public interface IPackageManager extends IInterface {
    PackageInfo getPackageInfo(String packageName, int flags) throws NameNotFoundException;

    PackageInfo getPackageInfo(String packageName, long versionCode, int flags)
            throws NameNotFoundException;

    int getPackageUid(String packageName, int userId) throws NameNotFoundException;

    String[] getPackagesForUid(int uid);

    String getNameForUid(int uid);

    final class Stub {
        private Stub() {
        }

        public static IPackageManager asInterface(IBinder binder) {
            return new PackageService();
        }
    }

    final class PackageService extends Binder implements IPackageManager {
        @Override
        public IBinder asBinder() {
            return this;
        }

        @Override
        public String getInterfaceDescriptor() {
            return "android.content.pm.IPackageManager";
        }

        @Override
        public PackageInfo getPackageInfo(String packageName, int flags)
                throws NameNotFoundException {
            return loadPackageInfo(packageName, flags);
        }

        @Override
        public PackageInfo getPackageInfo(String packageName, long versionCode, int flags)
                throws NameNotFoundException {
            return loadPackageInfo(packageName, flags);
        }

        @Override
        public int getPackageUid(String packageName, int userId) {
            return Process.myUid();
        }

        @Override
        public String[] getPackagesForUid(int uid) {
            String packageName = currentPackageName();
            return uid == Process.myUid() && packageName != null
                    ? new String[]{packageName}
                    : null;
        }

        @Override
        public String getNameForUid(int uid) {
            return uid == Process.myUid() ? currentPackageName() : null;
        }

        private static PackageInfo loadPackageInfo(String packageName, int flags)
                throws NameNotFoundException {
            android.app.Application application = ActivityThread.currentApplication();
            PackageManager manager = application == null
                    ? null
                    : application.getPackageManager();
            if (manager != null) return manager.getPackageInfo(packageName, flags);
            PackageInfo info = new PackageInfo();
            info.packageName = packageName;
            ApplicationInfo app = new ApplicationInfo();
            app.packageName = packageName;
            app.uid = Process.myUid();
            info.applicationInfo = app;
            return info;
        }

        private static String currentPackageName() {
            return ActivityThread.currentPackageName();
        }
    }
}
