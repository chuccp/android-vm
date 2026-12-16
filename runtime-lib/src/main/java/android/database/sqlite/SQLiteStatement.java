package android.database.sqlite;

public final class SQLiteStatement extends SQLiteProgram {
    SQLiteStatement(String sql, Object[] bindArgs) {
        super(sql, bindArgs);
    }

    public void execute() {}
    public long executeInsert() { return 1L; }
    public int executeUpdateDelete() { return 1; }
    public long simpleQueryForLong() { return 0L; }
    public String simpleQueryForString() { return null; }
    public java.io.InputStream simpleQueryForBlobFileDescriptor() { return null; }
    public String toString() { return "SQLiteStatement: " + mSql; }
}
