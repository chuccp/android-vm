package android.database.sqlite;

import java.util.ArrayList;
import java.util.List;

public final class SQLiteQuery extends SQLiteProgram {
    public String sql;
    public String[] bindArgs;
    public String[] columns = new String[0];
    public List<Object[]> rows = new ArrayList<>();

    public SQLiteQuery(String sql, String[] bindArgs) {
        this(null, sql, toObjects(bindArgs));
        this.bindArgs = bindArgs;
    }

    public SQLiteQuery(String sql, Object[] bindArgs) {
        this(null, sql, bindArgs);
    }

    public SQLiteQuery(SQLiteDatabase database, String sql, Object[] bindArgs) {
        super(database, sql, bindArgs);
        this.sql = sql == null ? "" : sql;
        if (bindArgs != null) {
            this.bindArgs = new String[bindArgs.length];
            for (int i = 0; i < bindArgs.length; i++) {
                Object value = i < mBindArgs.length ? mBindArgs[i] : bindArgs[i];
                this.bindArgs[i] = value == null ? null : String.valueOf(value);
            }
        }
    }

    private static Object[] toObjects(String[] args) {
        if (args == null) return null;
        Object[] out = new Object[args.length];
        System.arraycopy(args, 0, out, 0, args.length);
        return out;
    }

    public Object[] getBindArgs() {
        return mBindArgs;
    }

    @Override
    protected void setBind(int index, Object value) {
        super.setBind(index, value);
        if (bindArgs == null || bindArgs.length < mBindArgs.length) {
            bindArgs = new String[mBindArgs.length];
        }
        bindArgs[index - 1] = value == null ? null : String.valueOf(value);
    }
}