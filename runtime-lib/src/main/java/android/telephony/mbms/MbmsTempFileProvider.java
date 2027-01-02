package android.telephony.mbms;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import java.io.File;

/**
 * android.telephony.mbms.MbmsTempFileProvider（AOSP 公开面补齐）。
 *
 * <p>Guest 无 MBMS 临时文件 provider：空实现 provider，可被清单实例化。
 */
public class MbmsTempFileProvider extends ContentProvider {
    public static final String TEMP_FILE_DIR = "/data/user/0";
    public static final String TEMP_FILE_PREFIX = "shared_temp";

    public static Uri getUriForFile(android.content.Context context, String authority,
                                    File file) {
        return Uri.fromFile(file);
    }

    public static File getEmbmsTempFileDir(android.content.Context context) {
        return context != null ? context.getCacheDir() : null;
    }

    public static boolean isReadableFile(android.content.Context context, String fileName) {
        return false;
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs,
                        String sortOrder) {
        return null;
    }

    @Override
    public String getType(Uri uri) {
        return null;
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) {
        return null;
    }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) {
        return 0;
    }

    @Override
    public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        return 0;
    }
}
