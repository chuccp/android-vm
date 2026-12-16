package android.database.sqlite;

public final class SQLiteQuery {
    public String sql;
    public String[] bindArgs;
    public SQLiteQuery(String sql, String[] bindArgs) {
        this.sql = sql;
        this.bindArgs = bindArgs;
    }
}
