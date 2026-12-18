package android.content;

/**
 * Guest 侧 android.content.ContentProviderOperation（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ContentProviderOperation implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public ContentProviderOperation() {
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public static android.content.ContentProviderOperation.Builder newInsert(android.net.Uri a0) {
        return null;
    }

    public static android.content.ContentProviderOperation.Builder newUpdate(android.net.Uri a0) {
        return null;
    }

    public static android.content.ContentProviderOperation.Builder newDelete(android.net.Uri a0) {
        return null;
    }

    public static android.content.ContentProviderOperation.Builder newAssertQuery(android.net.Uri a0) {
        return null;
    }

    public static android.content.ContentProviderOperation.Builder newCall(android.net.Uri a0, java.lang.String a1, java.lang.String a2) {
        return null;
    }

    public android.net.Uri getUri() {
        return null;
    }

    public boolean isYieldAllowed() {
        return false;
    }

    public boolean isExceptionAllowed() {
        return false;
    }

    public boolean isInsert() {
        return false;
    }

    public boolean isDelete() {
        return false;
    }

    public boolean isUpdate() {
        return false;
    }

    public boolean isAssertQuery() {
        return false;
    }

    public boolean isCall() {
        return false;
    }

    public boolean isWriteOperation() {
        return false;
    }

    public boolean isReadOperation() {
        return false;
    }

    public android.content.ContentProviderResult apply(android.content.ContentProvider a0, android.content.ContentProviderResult[] a1, int a2) {
        return null;
    }

    public android.content.ContentValues resolveValueBackReferences(android.content.ContentProviderResult[] a0, int a1) {
        return null;
    }

    public android.os.Bundle resolveExtrasBackReferences(android.content.ContentProviderResult[] a0, int a1) {
        return null;
    }

    public java.lang.String[] resolveSelectionArgsBackReferences(android.content.ContentProviderResult[] a0, int a1) {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public class Builder {

        public Builder() {
        }

        public android.content.ContentProviderOperation build() {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withValues(android.content.ContentValues a0) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withValue(java.lang.String a0, java.lang.Object a1) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withValueBackReferences(android.content.ContentValues a0) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withValueBackReference(java.lang.String a0, int a1) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withValueBackReference(java.lang.String a0, int a1, java.lang.String a2) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withExtras(android.os.Bundle a0) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withExtra(java.lang.String a0, java.lang.Object a1) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withExtraBackReference(java.lang.String a0, int a1) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withExtraBackReference(java.lang.String a0, int a1, java.lang.String a2) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withSelection(java.lang.String a0, java.lang.String[] a1) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withSelectionBackReference(int a0, int a1) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withSelectionBackReference(int a0, int a1, java.lang.String a2) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withExpectedCount(int a0) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withYieldAllowed(boolean a0) {
            return null;
        }

        public android.content.ContentProviderOperation.Builder withExceptionAllowed(boolean a0) {
            return null;
        }
    }
}
