package android.app.usage;

/**
 * Guest 侧 android.app.usage.StorageStats（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class StorageStats implements android.os.Parcelable {

    public static final int APP_DATA_TYPE_FILE_TYPE_APK = 3;
    public static final int APP_DATA_TYPE_FILE_TYPE_CURRENT_PROFILE = 2;
    public static final int APP_DATA_TYPE_FILE_TYPE_DEXOPT_ARTIFACT = 0;
    public static final int APP_DATA_TYPE_FILE_TYPE_DM = 4;
    public static final int APP_DATA_TYPE_FILE_TYPE_REFERENCE_PROFILE = 1;
    public static final int APP_DATA_TYPE_LIB = 5;
    public static final android.os.Parcelable.Creator CREATOR = null;

    public StorageStats() {
    }

    public long getAppBytes() {
        return 0L;
    }

    public long getAppBytesByDataType(int a0) {
        return 0L;
    }

    public long getDataBytes() {
        return 0L;
    }

    public long getCacheBytes() {
        return 0L;
    }

    public long getExternalCacheBytes() {
        return 0L;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
