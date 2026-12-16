package android.database.sqlite;

public abstract class SQLiteProgram {
    protected final String mSql;
    protected final String[] mBindArgs;

    protected SQLiteProgram(String sql, Object[] bindArgs) {
        mSql = sql == null ? "" : sql;
        mBindArgs = new String[bindArgs == null ? 0 : bindArgs.length];
        if (bindArgs != null) {
            for (int i = 0; i < bindArgs.length; i++) {
                mBindArgs[i] = bindArgs[i] == null ? null : String.valueOf(bindArgs[i]);
            }
        }
    }

    public void bindNull(int index) { setBind(index, null); }
    public void bindString(int index, String value) { setBind(index, value); }
    public void bindLong(int index, long value) { setBind(index, Long.toString(value)); }
    public void bindDouble(int index, double value) { setBind(index, Double.toString(value)); }
    public void bindBlob(int index, byte[] value) {
        setBind(index, value == null ? null : new String(value));
    }

    protected void setBind(int index, String value) {
        if (index >= 1 && index <= mBindArgs.length) mBindArgs[index - 1] = value;
    }

    public void clearBindings() {
        for (int i = 0; i < mBindArgs.length; i++) mBindArgs[i] = null;
    }

    public void close() {}
}
