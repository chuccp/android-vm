package android.os.storage;

/**
 * Guest 侧 android.os.storage.StorageManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class StorageManager {

    public static final java.lang.String ACTION_CLEAR_APP_CACHE = "android.os.storage.action.CLEAR_APP_CACHE";
    public static final java.lang.String ACTION_MANAGE_STORAGE = "android.os.storage.action.MANAGE_STORAGE";
    public static final java.lang.String EXTRA_REQUESTED_BYTES = "android.os.storage.extra.REQUESTED_BYTES";
    public static final java.lang.String EXTRA_UUID = "android.os.storage.extra.UUID";
    public static final java.util.UUID UUID_DEFAULT = null;

    public StorageManager() {
    }

    public void registerStorageVolumeCallback(java.util.concurrent.Executor a0, android.os.storage.StorageManager.StorageVolumeCallback a1) {
    }

    public void unregisterStorageVolumeCallback(android.os.storage.StorageManager.StorageVolumeCallback a0) {
    }

    public boolean mountObb(java.lang.String a0, java.lang.String a1, android.os.storage.OnObbStateChangeListener a2) {
        return false;
    }

    public android.app.PendingIntent getManageSpaceActivityIntent(java.lang.String a0, int a1) {
        return null;
    }

    public boolean unmountObb(java.lang.String a0, boolean a1, android.os.storage.OnObbStateChangeListener a2) {
        return false;
    }

    public boolean isObbMounted(java.lang.String a0) {
        return false;
    }

    public java.lang.String getMountedObbPath(java.lang.String a0) {
        return null;
    }

    public java.util.UUID getUuidForPath(java.io.File a0) {
        return null;
    }

    public boolean isAllocationSupported(java.io.FileDescriptor a0) {
        return false;
    }

    public android.os.storage.StorageVolume getStorageVolume(java.io.File a0) {
        return null;
    }

    public android.os.storage.StorageVolume getStorageVolume(android.net.Uri a0) {
        return null;
    }

    public java.util.List getStorageVolumes() {
        return null;
    }

    public java.util.List getStorageVolumesIncludingSharedProfiles() {
        return null;
    }

    public java.util.List getRecentStorageVolumes() {
        return null;
    }

    public android.os.storage.StorageVolume getPrimaryStorageVolume() {
        return null;
    }

    public boolean isEncrypted(java.io.File a0) {
        return false;
    }

    public android.os.ParcelFileDescriptor openProxyFileDescriptor(int a0, android.os.ProxyFileDescriptorCallback a1, android.os.Handler a2) {
        return null;
    }

    public long getCacheQuotaBytes(java.util.UUID a0) {
        return 0L;
    }

    public long getCacheSizeBytes(java.util.UUID a0) {
        return 0L;
    }

    public long getAllocatableBytes(java.util.UUID a0) {
        return 0L;
    }

    public void allocateBytes(java.util.UUID a0, long a1) {
    }

    public void allocateBytes(java.io.FileDescriptor a0, long a1) {
    }

    public void setCacheBehaviorGroup(java.io.File a0, boolean a1) {
    }

    public boolean isCacheBehaviorGroup(java.io.File a0) {
        return false;
    }

    public void setCacheBehaviorTombstone(java.io.File a0, boolean a1) {
    }

    public boolean isCacheBehaviorTombstone(java.io.File a0) {
        return false;
    }

    public boolean isCheckpointSupported() {
        return false;
    }

    public class StorageVolumeCallback {

        public StorageVolumeCallback() {
        }

        public void onStateChanged(android.os.storage.StorageVolume a0) {
        }
    }
}
