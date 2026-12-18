package android.os;

/**
 * Guest 侧 android.os.DropBoxManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DropBoxManager {

    public static final java.lang.String ACTION_DROPBOX_ENTRY_ADDED = "android.intent.action.DROPBOX_ENTRY_ADDED";
    public static final java.lang.String EXTRA_DROPPED_COUNT = "android.os.extra.DROPPED_COUNT";
    public static final java.lang.String EXTRA_TAG = "tag";
    public static final java.lang.String EXTRA_TIME = "time";
    public static final int IS_EMPTY = 1;
    public static final int IS_GZIPPED = 4;
    public static final int IS_TEXT = 2;

    public DropBoxManager() {
    }

    public void addText(java.lang.String a0, java.lang.String a1) {
    }

    public void addData(java.lang.String a0, byte[] a1, int a2) {
    }

    public void addFile(java.lang.String a0, java.io.File a1, int a2) {
    }

    public boolean isTagEnabled(java.lang.String a0) {
        return false;
    }

    public android.os.DropBoxManager.Entry getNextEntry(java.lang.String a0, long a1) {
        return null;
    }

    public class Entry implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public Entry() {
        }

        public Entry(java.lang.String a0, long a1) {
        }

        public Entry(java.lang.String a0, long a1, java.lang.String a2) {
        }

        public Entry(java.lang.String a0, long a1, byte[] a2, int a3) {
        }

        public Entry(java.lang.String a0, long a1, android.os.ParcelFileDescriptor a2, int a3) {
        }

        public Entry(java.lang.String a0, long a1, java.io.File a2, int a3) {
        }

        public void close() {
        }

        public java.lang.String getTag() {
            return null;
        }

        public long getTimeMillis() {
            return 0L;
        }

        public int getFlags() {
            return 0;
        }

        public java.lang.String getText(int a0) {
            return null;
        }

        public java.io.InputStream getInputStream() {
            return null;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }
    }
}
