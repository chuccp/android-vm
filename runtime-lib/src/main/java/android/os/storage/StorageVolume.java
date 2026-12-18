package android.os.storage;

/**
 * Guest 侧 android.os.storage.StorageVolume（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class StorageVolume implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final java.lang.String EXTRA_STORAGE_VOLUME = "android.os.storage.extra.STORAGE_VOLUME";

    public StorageVolume() {
    }

    public java.io.File getDirectory() {
        return null;
    }

    public java.lang.String getDescription(android.content.Context a0) {
        return null;
    }

    public boolean isPrimary() {
        return false;
    }

    public boolean isRemovable() {
        return false;
    }

    public boolean isEmulated() {
        return false;
    }

    public android.os.UserHandle getOwner() {
        return null;
    }

    public java.util.UUID getStorageUuid() {
        return null;
    }

    public java.lang.String getUuid() {
        return null;
    }

    public java.lang.String getMediaStoreVolumeName() {
        return null;
    }

    public java.lang.String getState() {
        return null;
    }

    public android.content.Intent createAccessIntent(java.lang.String a0) {
        return null;
    }

    public android.content.Intent createOpenDocumentTreeIntent() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
