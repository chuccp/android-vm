package android.content;

import android.content.res.AssetManager;
import android.content.res.Resources;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.SharedPreferences;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;

/** Guest-owned base wrapper used by Activity and themed contexts. */
public class ContextWrapper extends Context {
    private Context mBase;

    public ContextWrapper() {
    }

    public ContextWrapper(Context base) {
        mBase = base;
    }

    protected void attachBaseContext(Context base) {
        mBase = base;
    }

    public Context getBaseContext() {
        return mBase;
    }

    @Override
    public Context getApplicationContext() {
        return mBase == null ? this : mBase.getApplicationContext();
    }

    @Override
    public String getPackageName() {
        return mBase == null ? null : mBase.getPackageName();
    }

    @Override
    public Resources getResources() {
        // AOSP ContextWrapper：资源面完全委托给 base context（Activity 的 base
        // 是应用 ContextImpl 同构体）。缺失此覆写时该类会落到 api_stubs 的
        // 默认空实现，getResources() 返回 null，guest 侧
        // getResources().getDisplayMetrics() 直接 NPE。
        return mBase == null ? super.getResources() : mBase.getResources();
    }

    @Override
    public AssetManager getAssets() {
        return mBase == null ? null : mBase.getAssets();
    }

    @Override
    public Object getSystemService(String name) {
        return mBase == null
                ? super.getSystemService(name)
                : mBase.getSystemService(name);
    }

    @Override
    public void startActivity(Intent intent) {
        if (mBase == null) {
            throw new IllegalStateException("base context is null");
        }
        mBase.startActivity(intent);
    }

    @Override
    public File getFilesDir() {
        return mBase == null ? super.getFilesDir() : mBase.getFilesDir();
    }

    @Override
    public File getCacheDir() {
        return mBase == null ? super.getCacheDir() : mBase.getCacheDir();
    }

    @Override
    public File getCodeCacheDir() {
        return mBase == null ? super.getCodeCacheDir() : mBase.getCodeCacheDir();
    }

    @Override
    public File getDataDir() {
        return mBase == null ? super.getDataDir() : mBase.getDataDir();
    }

    @Override
    public File getNoBackupFilesDir() {
        return mBase == null ? super.getNoBackupFilesDir() : mBase.getNoBackupFilesDir();
    }

    @Override
    public File getFileStreamPath(String name) {
        return mBase == null ? super.getFileStreamPath(name) : mBase.getFileStreamPath(name);
    }

    @Override
    public File getDatabasePath(String name) {
        return mBase == null ? super.getDatabasePath(name) : mBase.getDatabasePath(name);
    }

    @Override
    public File getDir(String name, int mode) {
        return mBase == null ? super.getDir(name, mode) : mBase.getDir(name, mode);
    }

    @Override
    public File getExternalCacheDir() {
        return mBase == null ? super.getExternalCacheDir() : mBase.getExternalCacheDir();
    }

    @Override
    public File[] getExternalCacheDirs() {
        return mBase == null ? super.getExternalCacheDirs() : mBase.getExternalCacheDirs();
    }

    @Override
    public File getExternalFilesDir(String type) {
        return mBase == null ? super.getExternalFilesDir(type) : mBase.getExternalFilesDir(type);
    }

    @Override
    public File[] getExternalFilesDirs(String type) {
        return mBase == null ? super.getExternalFilesDirs(type) : mBase.getExternalFilesDirs(type);
    }

    @Override
    public File[] getExternalMediaDirs() {
        return mBase == null ? super.getExternalMediaDirs() : mBase.getExternalMediaDirs();
    }

    @Override
    public File getObbDir() {
        return mBase == null ? super.getObbDir() : mBase.getObbDir();
    }

    @Override
    public File[] getObbDirs() {
        return mBase == null ? super.getObbDirs() : mBase.getObbDirs();
    }

    @Override
    public String[] databaseList() {
        return mBase == null ? super.databaseList() : mBase.databaseList();
    }

    @Override
    public boolean deleteDatabase(String name) {
        return mBase == null ? super.deleteDatabase(name) : mBase.deleteDatabase(name);
    }

    @Override
    public boolean deleteFile(String name) {
        return mBase == null ? super.deleteFile(name) : mBase.deleteFile(name);
    }

    @Override
    public boolean deleteSharedPreferences(String name) {
        return mBase == null ? super.deleteSharedPreferences(name) : mBase.deleteSharedPreferences(name);
    }

    @Override
    public String[] fileList() {
        return mBase == null ? super.fileList() : mBase.fileList();
    }

    @Override
    public SharedPreferences getSharedPreferences(String name, int mode) {
        return mBase == null ? super.getSharedPreferences(name, mode) : mBase.getSharedPreferences(name, mode);
    }

    @Override
    public FileInputStream openFileInput(String name) throws FileNotFoundException {
        return mBase == null ? super.openFileInput(name) : mBase.openFileInput(name);
    }

    @Override
    public FileOutputStream openFileOutput(String name, int mode) throws FileNotFoundException {
        return mBase == null ? super.openFileOutput(name, mode) : mBase.openFileOutput(name, mode);
    }

    @Override
    public ApplicationInfo getApplicationInfo() {
        return mBase == null ? super.getApplicationInfo() : mBase.getApplicationInfo();
    }

    @Override
    public ContentResolver getContentResolver() {
        return mBase == null ? super.getContentResolver() : mBase.getContentResolver();
    }

    @Override
    public android.os.Looper getMainLooper() {
        return mBase == null ? super.getMainLooper() : mBase.getMainLooper();
    }

    @Override
    public ClassLoader getClassLoader() {
        return mBase == null ? super.getClassLoader() : mBase.getClassLoader();
    }

    @Override
    public PackageManager getPackageManager() {
        return mBase == null ? super.getPackageManager() : mBase.getPackageManager();
    }

    @Override
    public String getPackageCodePath() {
        return mBase == null ? super.getPackageCodePath() : mBase.getPackageCodePath();
    }

    @Override
    public String getPackageResourcePath() {
        return mBase == null ? super.getPackageResourcePath() : mBase.getPackageResourcePath();
    }

    @Override
    public int checkCallingOrSelfPermission(String permission) {
        return mBase == null ? super.checkCallingOrSelfPermission(permission)
                : mBase.checkCallingOrSelfPermission(permission);
    }

    @Override
    public int checkPermission(String permission, int pid, int uid) {
        return mBase == null ? super.checkPermission(permission, pid, uid)
                : mBase.checkPermission(permission, pid, uid);
    }
}
