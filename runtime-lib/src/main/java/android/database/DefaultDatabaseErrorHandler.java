package android.database;

import android.database.sqlite.SQLiteDatabase;

/** Default database corruption handler used by SQLiteOpenHelper. */
public final class DefaultDatabaseErrorHandler implements DatabaseErrorHandler {
    public DefaultDatabaseErrorHandler() {}

    @Override
    public void onCorruption(SQLiteDatabase dbObj) {
        // Minimal semantics: keep the database usable; full Android deletes the corrupt file.
    }
}