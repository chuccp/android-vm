package android.content;

/**
 * Guest 侧 android.content.ContentProviderClient（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ContentProviderClient implements java.lang.AutoCloseable {

    public ContentProviderClient() {
    }

    public android.database.Cursor query(android.net.Uri a0, java.lang.String[] a1, java.lang.String a2, java.lang.String[] a3, java.lang.String a4) {
        return null;
    }

    public android.database.Cursor query(android.net.Uri a0, java.lang.String[] a1, java.lang.String a2, java.lang.String[] a3, java.lang.String a4, android.os.CancellationSignal a5) {
        return null;
    }

    public android.database.Cursor query(android.net.Uri a0, java.lang.String[] a1, android.os.Bundle a2, android.os.CancellationSignal a3) {
        return null;
    }

    public java.lang.String getType(android.net.Uri a0) {
        return null;
    }

    public java.lang.String[] getStreamTypes(android.net.Uri a0, java.lang.String a1) {
        return null;
    }

    public android.net.Uri canonicalize(android.net.Uri a0) {
        return null;
    }

    public android.net.Uri uncanonicalize(android.net.Uri a0) {
        return null;
    }

    public boolean refresh(android.net.Uri a0, android.os.Bundle a1, android.os.CancellationSignal a2) {
        return false;
    }

    public android.net.Uri insert(android.net.Uri a0, android.content.ContentValues a1) {
        return null;
    }

    public android.net.Uri insert(android.net.Uri a0, android.content.ContentValues a1, android.os.Bundle a2) {
        return null;
    }

    public int bulkInsert(android.net.Uri a0, android.content.ContentValues[] a1) {
        return 0;
    }

    public int delete(android.net.Uri a0, java.lang.String a1, java.lang.String[] a2) {
        return 0;
    }

    public int delete(android.net.Uri a0, android.os.Bundle a1) {
        return 0;
    }

    public int update(android.net.Uri a0, android.content.ContentValues a1, java.lang.String a2, java.lang.String[] a3) {
        return 0;
    }

    public int update(android.net.Uri a0, android.content.ContentValues a1, android.os.Bundle a2) {
        return 0;
    }

    public android.os.ParcelFileDescriptor openFile(android.net.Uri a0, java.lang.String a1) {
        return null;
    }

    public android.os.ParcelFileDescriptor openFile(android.net.Uri a0, java.lang.String a1, android.os.CancellationSignal a2) {
        return null;
    }

    public android.content.res.AssetFileDescriptor openAssetFile(android.net.Uri a0, java.lang.String a1) {
        return null;
    }

    public android.content.res.AssetFileDescriptor openAssetFile(android.net.Uri a0, java.lang.String a1, android.os.CancellationSignal a2) {
        return null;
    }

    public android.content.res.AssetFileDescriptor openTypedAssetFileDescriptor(android.net.Uri a0, java.lang.String a1, android.os.Bundle a2) {
        return null;
    }

    public android.content.res.AssetFileDescriptor openTypedAssetFileDescriptor(android.net.Uri a0, java.lang.String a1, android.os.Bundle a2, android.os.CancellationSignal a3) {
        return null;
    }

    public android.content.res.AssetFileDescriptor openTypedAssetFile(android.net.Uri a0, java.lang.String a1, android.os.Bundle a2, android.os.CancellationSignal a3) {
        return null;
    }

    public android.content.ContentProviderResult[] applyBatch(java.util.ArrayList a0) {
        return null;
    }

    public android.content.ContentProviderResult[] applyBatch(java.lang.String a0, java.util.ArrayList a1) {
        return null;
    }

    public android.os.Bundle call(java.lang.String a0, java.lang.String a1, android.os.Bundle a2) {
        return null;
    }

    public android.os.Bundle call(java.lang.String a0, java.lang.String a1, java.lang.String a2, android.os.Bundle a3) {
        return null;
    }

    public void close() {
    }

    public boolean release() {
        return false;
    }

    public void finalize() {
    }

    public android.content.ContentProvider getLocalContentProvider() {
        return null;
    }
}
