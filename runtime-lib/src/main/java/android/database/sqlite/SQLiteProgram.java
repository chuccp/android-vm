package android.database.sqlite;

/** AOSP SQLiteProgram bind-argument storage (typed). */
public abstract class SQLiteProgram extends SQLiteClosable {
    protected final SQLiteDatabase mDatabase;
    protected final String mSql;
    protected final Object[] mBindArgs;
    protected boolean mClosed;

    protected SQLiteProgram(SQLiteDatabase database, String sql, Object[] bindArgs) {
        mDatabase = database;
        mSql = sql == null ? "" : sql;
        int placeholders = countPlaceholders(mSql);
        int count = bindArgs != null ? bindArgs.length : 0;
        if (placeholders > count) count = placeholders;
        mBindArgs = new Object[count];
        if (bindArgs != null) {
            System.arraycopy(bindArgs, 0, mBindArgs, 0, bindArgs.length);
        }
    }

    private static int countPlaceholders(String sql) {
        int count = 0;
        char quote = 0;
        for (int i = 0; i < sql.length(); i++) {
            char c = sql.charAt(i);
            if (quote != 0) {
                if (c == quote) quote = 0;
                continue;
            }
            if (c == '\'' || c == '"' || c == '`') {
                quote = c;
            } else if (c == '?') {
                count++;
            }
        }
        return count;
    }

    public void bindNull(int index) { setBind(index, null); }

    public void bindLong(int index, long value) { setBind(index, Long.valueOf(value)); }

    public void bindDouble(int index, double value) { setBind(index, Double.valueOf(value)); }

    public void bindString(int index, String value) { setBind(index, value); }

    public void bindBlob(int index, byte[] value) { setBind(index, value); }

    public void bindAllArgsAsStrings(String[] bindArgs) {
        if (bindArgs == null) return;
        for (int i = 0; i < bindArgs.length && i < mBindArgs.length; i++) {
            mBindArgs[i] = bindArgs[i];
        }
    }

    protected void setBind(int index, Object value) {
        if (index < 1 || index > mBindArgs.length) {
            throw new IllegalArgumentException("Cannot bind argument at index " + index
                    + " because the index is out of range. The statement has "
                    + mBindArgs.length + " parameters.");
        }
        mBindArgs[index - 1] = value;
    }

    public void clearBindings() {
        for (int i = 0; i < mBindArgs.length; i++) mBindArgs[i] = null;
    }

    @Override
    protected void onAllReferencesReleased() {
        mClosed = true;
    }

    public final String toString() {
        return "SQLiteProgram: " + mSql;
    }
}