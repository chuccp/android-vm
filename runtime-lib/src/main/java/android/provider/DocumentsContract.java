package android.provider;

/**
 * Guest 侧 android.provider.DocumentsContract（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class DocumentsContract {

    public static final java.lang.String ACTION_DOCUMENT_SETTINGS = "android.provider.action.DOCUMENT_SETTINGS";
    public static final java.lang.String EXTRA_ERROR = "error";
    public static final java.lang.String EXTRA_EXCLUDE_SELF = "android.provider.extra.EXCLUDE_SELF";
    public static final java.lang.String EXTRA_INFO = "info";
    public static final java.lang.String EXTRA_INITIAL_URI = "android.provider.extra.INITIAL_URI";
    public static final java.lang.String EXTRA_LOADING = "loading";
    public static final java.lang.String EXTRA_ORIENTATION = "android.provider.extra.ORIENTATION";
    public static final java.lang.String EXTRA_PROMPT = "android.provider.extra.PROMPT";
    public static final java.lang.String METADATA_EXIF = "android:documentExif";
    public static final java.lang.String METADATA_TREE_COUNT = "android:metadataTreeCount";
    public static final java.lang.String METADATA_TREE_SIZE = "android:metadataTreeSize";
    public static final java.lang.String METADATA_TYPES = "android:documentMetadataTypes";
    public static final java.lang.String PROVIDER_INTERFACE = "android.content.action.DOCUMENTS_PROVIDER";
    public static final java.lang.String QUERY_ARG_DISPLAY_NAME = "android:query-arg-display-name";
    public static final java.lang.String QUERY_ARG_EXCLUDE_MEDIA = "android:query-arg-exclude-media";
    public static final java.lang.String QUERY_ARG_FILE_SIZE_OVER = "android:query-arg-file-size-over";
    public static final java.lang.String QUERY_ARG_LAST_MODIFIED_AFTER = "android:query-arg-last-modified-after";
    public static final java.lang.String QUERY_ARG_MIME_TYPES = "android:query-arg-mime-types";

    public DocumentsContract() {
    }

    public static android.net.Uri buildRootsUri(java.lang.String a0) {
        return null;
    }

    public static android.net.Uri buildRootUri(java.lang.String a0, java.lang.String a1) {
        return null;
    }

    public static android.net.Uri buildRecentDocumentsUri(java.lang.String a0, java.lang.String a1) {
        return null;
    }

    public static android.net.Uri buildTreeDocumentUri(java.lang.String a0, java.lang.String a1) {
        return null;
    }

    public static android.net.Uri buildDocumentUri(java.lang.String a0, java.lang.String a1) {
        return null;
    }

    public static android.net.Uri buildDocumentUriUsingTree(android.net.Uri a0, java.lang.String a1) {
        return null;
    }

    public static android.net.Uri buildChildDocumentsUri(java.lang.String a0, java.lang.String a1) {
        return null;
    }

    public static android.net.Uri buildChildDocumentsUriUsingTree(android.net.Uri a0, java.lang.String a1) {
        return null;
    }

    public static android.net.Uri buildSearchDocumentsUri(java.lang.String a0, java.lang.String a1, java.lang.String a2) {
        return null;
    }

    public static boolean isDocumentUri(android.content.Context a0, android.net.Uri a1) {
        return false;
    }

    public static boolean isRootsUri(android.content.Context a0, android.net.Uri a1) {
        return false;
    }

    public static boolean isRootUri(android.content.Context a0, android.net.Uri a1) {
        return false;
    }

    public static boolean isTreeUri(android.net.Uri a0) {
        return false;
    }

    public static java.lang.String getRootId(android.net.Uri a0) {
        return null;
    }

    public static java.lang.String getDocumentId(android.net.Uri a0) {
        return null;
    }

    public static java.lang.String getTreeDocumentId(android.net.Uri a0) {
        return null;
    }

    public static java.lang.String getSearchDocumentsQuery(android.net.Uri a0) {
        return null;
    }

    public static android.graphics.Bitmap getDocumentThumbnail(android.content.ContentResolver a0, android.net.Uri a1, android.graphics.Point a2, android.os.CancellationSignal a3) {
        return null;
    }

    public static android.net.Uri createDocument(android.content.ContentResolver a0, android.net.Uri a1, java.lang.String a2, java.lang.String a3) {
        return null;
    }

    public static boolean isChildDocument(android.content.ContentResolver a0, android.net.Uri a1, android.net.Uri a2) {
        return false;
    }

    public static android.net.Uri renameDocument(android.content.ContentResolver a0, android.net.Uri a1, java.lang.String a2) {
        return null;
    }

    public static boolean deleteDocument(android.content.ContentResolver a0, android.net.Uri a1) {
        return false;
    }

    public static android.net.Uri copyDocument(android.content.ContentResolver a0, android.net.Uri a1, android.net.Uri a2) {
        return null;
    }

    public static android.net.Uri moveDocument(android.content.ContentResolver a0, android.net.Uri a1, android.net.Uri a2, android.net.Uri a3) {
        return null;
    }

    public static boolean removeDocument(android.content.ContentResolver a0, android.net.Uri a1, android.net.Uri a2) {
        return false;
    }

    public static void ejectRoot(android.content.ContentResolver a0, android.net.Uri a1) {
    }

    public static android.os.Bundle getDocumentMetadata(android.content.ContentResolver a0, android.net.Uri a1) {
        return null;
    }

    public static android.provider.DocumentsContract.Path findDocumentPath(android.content.ContentResolver a0, android.net.Uri a1) {
        return null;
    }

    public static android.content.IntentSender createWebLinkIntent(android.content.ContentResolver a0, android.net.Uri a1, android.os.Bundle a2) {
        return null;
    }

    public final class Document {

        public static final java.lang.String COLUMN_DISPLAY_NAME = "_display_name";
        public static final java.lang.String COLUMN_DOCUMENT_ID = "document_id";
        public static final java.lang.String COLUMN_FLAGS = "flags";
        public static final java.lang.String COLUMN_ICON = "icon";
        public static final java.lang.String COLUMN_LAST_MODIFIED = "last_modified";
        public static final java.lang.String COLUMN_MIME_TYPE = "mime_type";
        public static final java.lang.String COLUMN_SIZE = "_size";
        public static final java.lang.String COLUMN_SUMMARY = "summary";
        public static final int FLAG_DIR_BLOCKS_OPEN_DOCUMENT_TREE = 32768;
        public static final int FLAG_DIR_PREFERS_GRID = 16;
        public static final int FLAG_DIR_PREFERS_LAST_MODIFIED = 32;
        public static final int FLAG_DIR_SUPPORTS_CREATE = 8;
        public static final int FLAG_PARTIAL = 8192;
        public static final int FLAG_SUPPORTS_COPY = 128;
        public static final int FLAG_SUPPORTS_DELETE = 4;
        public static final int FLAG_SUPPORTS_METADATA = 16384;
        public static final int FLAG_SUPPORTS_MOVE = 256;
        public static final int FLAG_SUPPORTS_REMOVE = 1024;
        public static final int FLAG_SUPPORTS_RENAME = 64;
        public static final int FLAG_SUPPORTS_SETTINGS = 2048;
        public static final int FLAG_SUPPORTS_THUMBNAIL = 1;
        public static final int FLAG_SUPPORTS_WRITE = 2;
        public static final int FLAG_VIRTUAL_DOCUMENT = 512;
        public static final int FLAG_WEB_LINKABLE = 4096;
        public static final java.lang.String MIME_TYPE_DIR = "vnd.android.document/directory";

        public Document() {
        }
    }

    public final class Path implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public Path() {
        }

        public Path(java.lang.String a0, java.util.List a1) {
        }

        public java.lang.String getRootId() {
            return null;
        }

        public java.util.List getPath() {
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

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public int describeContents() {
            return 0;
        }
    }

    public final class Root {

        public static final java.lang.String COLUMN_AVAILABLE_BYTES = "available_bytes";
        public static final java.lang.String COLUMN_CAPACITY_BYTES = "capacity_bytes";
        public static final java.lang.String COLUMN_DOCUMENT_ID = "document_id";
        public static final java.lang.String COLUMN_FLAGS = "flags";
        public static final java.lang.String COLUMN_ICON = "icon";
        public static final java.lang.String COLUMN_MIME_TYPES = "mime_types";
        public static final java.lang.String COLUMN_QUERY_ARGS = "query_args";
        public static final java.lang.String COLUMN_ROOT_ID = "root_id";
        public static final java.lang.String COLUMN_SUMMARY = "summary";
        public static final java.lang.String COLUMN_TITLE = "title";
        public static final int FLAG_EMPTY = 64;
        public static final int FLAG_LOCAL_ONLY = 2;
        public static final int FLAG_SUPPORTS_CREATE = 1;
        public static final int FLAG_SUPPORTS_EJECT = 32;
        public static final int FLAG_SUPPORTS_IS_CHILD = 16;
        public static final int FLAG_SUPPORTS_RECENTS = 4;
        public static final int FLAG_SUPPORTS_SEARCH = 8;
        public static final java.lang.String MIME_TYPE_ITEM = "vnd.android.document/root";

        public Root() {
        }
    }
}
