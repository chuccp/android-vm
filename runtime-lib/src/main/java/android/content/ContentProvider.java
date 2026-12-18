package android.content;

import android.content.pm.ProviderInfo;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.CancellationSignal;

/** Provider lifecycle and overload delegation; routing stays in the runtime seam. */
public abstract class ContentProvider {
    private Context mContext;

    public ContentProvider() {
    }

    public void attachInfo(Context context, ProviderInfo info) {
        mContext = context;
    }

    public final Context getContext() {
        return mContext;
    }

    public boolean onCreate() {
        return true;
    }

    public abstract Cursor query(Uri uri, String[] projection, String selection,
                                 String[] selectionArgs, String sortOrder);

    public abstract String getType(Uri uri);

    public abstract Uri insert(Uri uri, ContentValues values);

    public abstract int delete(Uri uri, String selection, String[] selectionArgs);

    public abstract int update(Uri uri, ContentValues values, String selection,
                               String[] selectionArgs);

    public Cursor query(Uri uri, String[] projection, String selection,
                        String[] selectionArgs, String sortOrder,
                        CancellationSignal cancellationSignal) {
        return query(uri, projection, selection, selectionArgs, sortOrder);
    }

    public Cursor query(Uri uri, String[] projection, Bundle queryArgs,
                        CancellationSignal cancellationSignal) {
        return query(uri, projection, null, null, null);
    }

    public Uri insert(Uri uri, ContentValues values, Bundle extras) {
        return insert(uri, values);
    }

    public int update(Uri uri, ContentValues values, Bundle extras) {
        return update(uri, values, null, null);
    }

    public int delete(Uri uri, Bundle extras) {
        return delete(uri, null, null);
    }

    public Bundle call(String method, String arg, Bundle extras) {
        return null;
    }

    public Bundle call(String authority, String method, String arg, Bundle extras) {
        return call(method, arg, extras);
    }

    public interface PipeDataWriter<T> {


        default void writeDataToPipe(android.os.ParcelFileDescriptor a0, android.net.Uri a1, java.lang.String a2, android.os.Bundle a3, T a4) {
        }
    }
}
