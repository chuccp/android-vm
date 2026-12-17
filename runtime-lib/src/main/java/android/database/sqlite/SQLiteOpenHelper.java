package android.database.sqlite;

import android.content.Context;
import android.database.DatabaseErrorHandler;

/** AOSP-shaped SQLiteOpenHelper backed by the host SQLite bridge. */
public abstract class SQLiteOpenHelper {
    private final Context mContext;
    private final String mName;
    private final SQLiteDatabase.CursorFactory mFactory;
    private final int mNewVersion;
    private final DatabaseErrorHandler mErrorHandler;
    private SQLiteDatabase mDatabase;
    private boolean mWriteAheadLoggingEnabled;

    public SQLiteOpenHelper(Context context, String name,
                            SQLiteDatabase.CursorFactory factory, int version) {
        this(context, name, factory, version, null);
    }

    public SQLiteOpenHelper(Context context, String name,
                            SQLiteDatabase.CursorFactory factory, int version,
                            DatabaseErrorHandler errorHandler) {
        mContext = context;
        mName = name;
        mFactory = factory;
        mNewVersion = version;
        mErrorHandler = errorHandler;
    }

    public String getDatabaseName() { return mName; }

    public void setWriteAheadLoggingEnabled(boolean enabled) {
        synchronized (this) {
            mWriteAheadLoggingEnabled = enabled;
            if (mDatabase != null && mDatabase.isOpen()) {
                if (enabled) mDatabase.enableWriteAheadLogging();
                else mDatabase.disableWriteAheadLogging();
            }
        }
    }

    public void setLookasideConfig(int slotSize, int slotCount) {}

    public SQLiteDatabase getWritableDatabase() {
        synchronized (this) {
            if (mDatabase != null && mDatabase.isOpen()) return mDatabase;
            SQLiteDatabase db = SQLiteDatabase.openOrCreateDatabase(
                    mName == null ? ":memory:" : mName, mContext, mFactory, mErrorHandler);
            boolean success = false;
            try {
                if (db.isReadOnly()) {
                    throw new SQLiteException("attempt to configure a read-only database");
                }
                db.setWriteAheadLoggingEnabledCompat(mWriteAheadLoggingEnabled);
                onConfigure(db);
                int version = db.getVersion();
                if (version != mNewVersion) {
                    if (mNewVersion <= 0) {
                        throw new SQLiteException("Version must be >= 1, was " + mNewVersion);
                    }
                    db.beginTransaction();
                    try {
                        if (version == 0) {
                            onCreate(db);
                        } else {
                            if (version > mNewVersion) {
                                onDowngrade(db, version, mNewVersion);
                            } else {
                                onUpgrade(db, version, mNewVersion);
                            }
                        }
                        db.setVersion(mNewVersion);
                        db.setTransactionSuccessful();
                    } finally {
                        db.endTransaction();
                    }
                }
                onOpen(db);
                mDatabase = db;
                success = true;
                return db;
            } finally {
                if (!success) {
                    try {
                        db.close();
                    } catch (Throwable ignored) {
                    }
                }
            }
        }
    }

    public SQLiteDatabase getReadableDatabase() {
        return getWritableDatabase();
    }

    public synchronized void close() {
        if (mDatabase != null) {
            mDatabase.close();
            mDatabase = null;
        }
    }

    public void onConfigure(SQLiteDatabase db) {}
    public abstract void onCreate(SQLiteDatabase db);
    public abstract void onUpgrade(SQLiteDatabase db, int oldVersion, int newVersion);

    public void onDowngrade(SQLiteDatabase db, int oldVersion, int newVersion) {
        throw new SQLiteException("Can't downgrade database from version " + oldVersion +
                " to " + newVersion);
    }

    public void onOpen(SQLiteDatabase db) {}
}