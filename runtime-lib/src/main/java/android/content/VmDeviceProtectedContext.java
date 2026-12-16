package android.content;

import android.content.pm.PackageManager;
import android.content.res.Resources;
import android.os.Bundle;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.FileNotFoundException;
import java.util.concurrent.Executor;

/**
 * Context wrapper whose storage APIs resolve under the device-protected
 * (/data/user_de/0/&lt;package&gt;) data root. File I/O continues to map guest
 * paths to the VM host data root.
 */
public class VmDeviceProtectedContext extends ContextWrapper {
    public VmDeviceProtectedContext(Context base) {
        super(base);
    }

    private File deDir(String rel) {
        String pkg = getPackageName();
        File dir = new File("/data/user_de/0/" + pkg + rel);
        if (!dir.isDirectory()) dir.mkdirs();
        return dir;
    }

    @Override
    public boolean isDeviceProtectedStorage() {
        return true;
    }

    @Override
    public File getDataDir() {
        File dir = new File("/data/user_de/0/" + getPackageName());
        if (!dir.isDirectory()) dir.mkdirs();
        return dir;
    }

    @Override
    public File getFilesDir() {
        return deDir("/files");
    }

    @Override
    public File getCacheDir() {
        return deDir("/cache");
    }

    @Override
    public File getCodeCacheDir() {
        return deDir("/code_cache");
    }

    @Override
    public File getNoBackupFilesDir() {
        return deDir("/no_backup");
    }

    @Override
    public File getDir(String name, int mode) {
        return deDir("/app_" + name);
    }

    @Override
    public File getDatabasePath(String name) {
        return ensureParent(new File(getDataDir(), "databases/" + name));
    }

    public File getSharedPreferencesPath(String name) {
        return ensureParent(new File(getDataDir(), "shared_prefs/" + name + ".xml"));
    }

    @Override
    public FileInputStream openFileInput(String name) throws FileNotFoundException {
        return new FileInputStream(new File(getFilesDir(), name));
    }

    @Override
    public FileOutputStream openFileOutput(String name, int mode)
            throws FileNotFoundException {
        File file = new File(getFilesDir(), name);
        ensureParent(file);
        return new FileOutputStream(file, (mode & 0x8000) != 0);
    }

    private static File ensureParent(File file) {
        File parent = file.getParentFile();
        if (parent != null && !parent.isDirectory()) parent.mkdirs();
        return file;
    }
}
