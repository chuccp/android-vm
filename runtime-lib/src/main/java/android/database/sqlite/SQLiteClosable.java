package android.database.sqlite;

/**
 * AOSP android.database.sqlite.SQLiteClosable：引用计数式资源关闭语义。
 * SQLiteDatabase / SQLiteProgram 等 SQLite 资源继承自该基类。
 */
public abstract class SQLiteClosable implements java.io.Closeable {
    private int mReferenceCount = 1;

    protected abstract void onAllReferencesReleased();

    @Deprecated
    protected void onAllReferencesReleasedFromContainer() {
        onAllReferencesReleased();
    }

    public void acquireReference() {
        synchronized (this) {
            if (mReferenceCount <= 0) {
                throw new IllegalStateException(
                        "attempt to re-acquire an already released object");
            }
            mReferenceCount++;
        }
    }

    public void releaseReference() {
        boolean refCountIsZero = false;
        synchronized (this) {
            if (mReferenceCount <= 0) return;
            refCountIsZero = --mReferenceCount == 0;
        }
        if (refCountIsZero) onAllReferencesReleased();
    }

    @Deprecated
    public void releaseReferenceFromContainer() {
        releaseReference();
    }

    @Override
    public void close() {
        releaseReference();
    }
}