package android.database.sqlite;

import android.content.Context;
import android.database.DatabaseErrorHandler;

/** Minimal Android-compatible SQLiteOpenHelper surface backed by SQLiteDatabase. */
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
        mWriteAheadLoggingEnabled = enabled;
        if (mDatabase != null) {
            if (enabled) mDatabase.enableWriteAheadLogging();
            else mDatabase.disableWriteAheadLogging();
        }
    }

    public void setLookasideConfig(int slotSize, int slotCount) {}

    public SQLiteDatabase getWritableDatabase() {
        synchronized (this) {
            if (mDatabase != null && mDatabase.isOpen()) return mDatabase;
            SQLiteDatabase db = SQLiteDatabase.openOrCreateDatabase(
                    mName == null ? ":memory:" : mName, mContext, mFactory, mErrorHandler);
            db.setWriteAheadLoggingEnabledCompat(mWriteAheadLoggingEnabled);
            int version = db.getVersion();
            if (version != mNewVersion) {
                if (version == 0) {
                    onCreate(db);
                } else if (version > mNewVersion) {
                    onDowngrade(db, version, mNewVersion);
                } else {
                    onUpgrade(db, version, mNewVersion);
                }
                db.setVersion(mNewVersion);
            }
            onConfigure(db);
            onOpen(db);
            mDatabase = db;
            return db;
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
