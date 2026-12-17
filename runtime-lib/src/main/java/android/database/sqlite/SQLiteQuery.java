package android.database.sqlite;

import java.util.ArrayList;
import java.util.List;

public final class SQLiteQuery {
    public String sql;
    public String[] bindArgs;
    public String[] columns = new String[0];
    public List<Object[]> rows = new ArrayList<>();

    public SQLiteQuery(String sql, String[] bindArgs) {
        this.sql = sql;
        this.bindArgs = bindArgs;
    }

    public SQLiteQuery(String sql, Object[] bindArgs) {
        this.sql = sql;
        if (bindArgs != null) {
            this.bindArgs = new String[bindArgs.length];
            for (int i = 0; i < bindArgs.length; i++) {
                this.bindArgs[i] = bindArgs[i] == null ? null : String.valueOf(bindArgs[i]);
            }
        }
    }
}
