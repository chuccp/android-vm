package android.content;

import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.IInterface;
import android.os.RemoteException;

import java.util.ArrayList;

/**
 * AOSP hidden framework interface: Binder-facing ContentProvider contract.
 * Some apps wrap/hook ContentProvider via this interface (e.g. IPC proxies),
 * so provide the standard method surface here.
 */
public interface IContentProvider extends IInterface {
    Cursor query(Uri url, String[] projection, String selection,
                 String[] selectionArgs, String sortOrder) throws RemoteException;

    Cursor query(Uri url, String[] projection, String selection,
                 String[] selectionArgs, String sortOrder,
                 CancellationSignal cancellationSignal) throws RemoteException;

    Cursor query(Uri url, String[] projection, Bundle queryArgs,
                 CancellationSignal cancellationSignal) throws RemoteException;

    String getType(Uri url) throws RemoteException;

    Uri insert(Uri url, ContentValues values) throws RemoteException;

    int bulkInsert(Uri url, ContentValues[] values) throws RemoteException;

    int delete(Uri url, String selection, String[] selectionArgs)
            throws RemoteException;

    int update(Uri url, ContentValues values, String selection,
               String[] selectionArgs) throws RemoteException;

    Bundle call(String callingPkg, String method, String arg, Bundle extras)
            throws RemoteException;

    ContentProviderResult[] applyBatch(String authority,
                                       ArrayList<ContentProviderOperation> operations)
            throws RemoteException;

    ContentProviderResult[] applyBatchAsBinder(String authority,
                                               ArrayList<ContentProviderOperation> operations)
            throws RemoteException;
}