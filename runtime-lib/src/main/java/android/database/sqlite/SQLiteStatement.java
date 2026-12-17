package android.database.sqlite;

/** AOSP SQLiteStatement backed by the host SQLite engine. */
public final class SQLiteStatement extends SQLiteProgram {
    SQLiteStatement(SQLiteDatabase database, String sql, Object[] bindArgs) {
        super(database, sql, bindArgs);
    }

    public void execute() {
        if (mDatabase == null) throw new IllegalStateException("statement is not attached to a database");
        mDatabase.executeStatement(mSql, mBindArgs);
    }

    public long executeInsert() {
        if (mDatabase == null) throw new IllegalStateException("statement is not attached to a database");
        return mDatabase.executeInsertStatement(mSql, mBindArgs);
    }

    public int executeUpdateDelete() {
        if (mDatabase == null) throw new IllegalStateException("statement is not attached to a database");
        return mDatabase.executeUpdateDeleteStatement(mSql, mBindArgs);
    }

    public long simpleQueryForLong() {
        if (mDatabase == null) throw new IllegalStateException("statement is not attached to a database");
        return mDatabase.simpleQueryForLongStatement(mSql, mBindArgs);
    }

    public String simpleQueryForString() {
        if (mDatabase == null) throw new IllegalStateException("statement is not attached to a database");
        return mDatabase.simpleQueryForStringStatement(mSql, mBindArgs);
    }

    public java.io.InputStream simpleQueryForBlobFileDescriptor() { return null; }
}