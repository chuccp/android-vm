package android.app;

/**
 * Guest 侧 android.app.DownloadManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DownloadManager {

    public static final java.lang.String ACTION_DOWNLOAD_COMPLETE = "android.intent.action.DOWNLOAD_COMPLETE";
    public static final java.lang.String ACTION_NOTIFICATION_CLICKED = "android.intent.action.DOWNLOAD_NOTIFICATION_CLICKED";
    public static final java.lang.String ACTION_VIEW_DOWNLOADS = "android.intent.action.VIEW_DOWNLOADS";
    public static final java.lang.String COLUMN_BYTES_DOWNLOADED_SO_FAR = "bytes_so_far";
    public static final java.lang.String COLUMN_DESCRIPTION = "description";
    public static final java.lang.String COLUMN_ID = "_id";
    public static final java.lang.String COLUMN_LAST_MODIFIED_TIMESTAMP = "last_modified_timestamp";
    public static final java.lang.String COLUMN_LOCAL_FILENAME = "local_filename";
    public static final java.lang.String COLUMN_LOCAL_URI = "local_uri";
    public static final java.lang.String COLUMN_MEDIAPROVIDER_URI = "mediaprovider_uri";
    public static final java.lang.String COLUMN_MEDIA_TYPE = "media_type";
    public static final java.lang.String COLUMN_REASON = "reason";
    public static final java.lang.String COLUMN_STATUS = "status";
    public static final java.lang.String COLUMN_TITLE = "title";
    public static final java.lang.String COLUMN_TOTAL_SIZE_BYTES = "total_size";
    public static final java.lang.String COLUMN_URI = "uri";
    public static final int ERROR_CANNOT_RESUME = 1008;
    public static final int ERROR_DEVICE_NOT_FOUND = 1007;
    public static final int ERROR_FILE_ALREADY_EXISTS = 1009;
    public static final int ERROR_FILE_ERROR = 1001;
    public static final int ERROR_HTTP_DATA_ERROR = 1004;
    public static final int ERROR_INSUFFICIENT_SPACE = 1006;
    public static final int ERROR_TOO_MANY_REDIRECTS = 1005;
    public static final int ERROR_UNHANDLED_HTTP_CODE = 1002;
    public static final int ERROR_UNKNOWN = 1000;
    public static final java.lang.String EXTRA_DOWNLOAD_ID = "extra_download_id";
    public static final java.lang.String EXTRA_NOTIFICATION_CLICK_DOWNLOAD_IDS = "extra_click_download_ids";
    public static final java.lang.String INTENT_EXTRAS_SORT_BY_SIZE = "android.app.DownloadManager.extra_sortBySize";
    public static final int PAUSED_QUEUED_FOR_WIFI = 3;
    public static final int PAUSED_UNKNOWN = 4;
    public static final int PAUSED_WAITING_FOR_NETWORK = 2;
    public static final int PAUSED_WAITING_TO_RETRY = 1;
    public static final int STATUS_FAILED = 16;
    public static final int STATUS_PAUSED = 4;
    public static final int STATUS_PENDING = 1;
    public static final int STATUS_RUNNING = 2;
    public static final int STATUS_SUCCESSFUL = 8;

    public DownloadManager() {
    }

    public long enqueue(android.app.DownloadManager.Request a0) {
        return 0L;
    }

    public int remove(long[] a0) {
        return 0;
    }

    public android.database.Cursor query(android.app.DownloadManager.Query a0) {
        return null;
    }

    public android.os.ParcelFileDescriptor openDownloadedFile(long a0) {
        return null;
    }

    public android.net.Uri getUriForDownloadedFile(long a0) {
        return null;
    }

    public java.lang.String getMimeTypeForDownloadedFile(long a0) {
        return null;
    }

    public static java.lang.Long getMaxBytesOverMobile(android.content.Context a0) {
        return null;
    }

    public static java.lang.Long getRecommendedMaxBytesOverMobile(android.content.Context a0) {
        return null;
    }

    public long addCompletedDownload(java.lang.String a0, java.lang.String a1, boolean a2, java.lang.String a3, java.lang.String a4, long a5, boolean a6) {
        return 0L;
    }

    public long addCompletedDownload(java.lang.String a0, java.lang.String a1, boolean a2, java.lang.String a3, java.lang.String a4, long a5, boolean a6, android.net.Uri a7, android.net.Uri a8) {
        return 0L;
    }

    public class Query {

        public Query() {
        }

        public android.app.DownloadManager.Query setFilterById(long[] a0) {
            return null;
        }

        public android.app.DownloadManager.Query setFilterByStatus(int a0) {
            return null;
        }
    }

    public class Request {

        public static final int NETWORK_MOBILE = 1;
        public static final int NETWORK_WIFI = 2;
        public static final int VISIBILITY_HIDDEN = 2;
        public static final int VISIBILITY_VISIBLE = 0;
        public static final int VISIBILITY_VISIBLE_NOTIFY_COMPLETED = 1;
        public static final int VISIBILITY_VISIBLE_NOTIFY_ONLY_COMPLETION = 3;

        public Request() {
        }

        public Request(android.net.Uri a0) {
        }

        public android.app.DownloadManager.Request setDestinationUri(android.net.Uri a0) {
            return null;
        }

        public android.app.DownloadManager.Request setDestinationInExternalFilesDir(android.content.Context a0, java.lang.String a1, java.lang.String a2) {
            return null;
        }

        public android.app.DownloadManager.Request setDestinationInExternalPublicDir(java.lang.String a0, java.lang.String a1) {
            return null;
        }

        public void allowScanningByMediaScanner() {
        }

        public android.app.DownloadManager.Request addRequestHeader(java.lang.String a0, java.lang.String a1) {
            return null;
        }

        public android.app.DownloadManager.Request setTitle(java.lang.CharSequence a0) {
            return null;
        }

        public android.app.DownloadManager.Request setDescription(java.lang.CharSequence a0) {
            return null;
        }

        public android.app.DownloadManager.Request setMimeType(java.lang.String a0) {
            return null;
        }

        public android.app.DownloadManager.Request setShowRunningNotification(boolean a0) {
            return null;
        }

        public android.app.DownloadManager.Request setNotificationVisibility(int a0) {
            return null;
        }

        public android.app.DownloadManager.Request setAllowedNetworkTypes(int a0) {
            return null;
        }

        public android.app.DownloadManager.Request setAllowedOverRoaming(boolean a0) {
            return null;
        }

        public android.app.DownloadManager.Request setAllowedOverMetered(boolean a0) {
            return null;
        }

        public android.app.DownloadManager.Request setRequiresCharging(boolean a0) {
            return null;
        }

        public android.app.DownloadManager.Request setRequiresDeviceIdle(boolean a0) {
            return null;
        }

        public android.app.DownloadManager.Request setVisibleInDownloadsUi(boolean a0) {
            return null;
        }
    }
}
