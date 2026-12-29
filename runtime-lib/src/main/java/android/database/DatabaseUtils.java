package android.database;

import android.content.ContentValues;
import android.database.sqlite.SQLiteDatabase;

/**
 * AOSP android.database.DatabaseUtils 公开面补齐。
 *
 * <p>查询计数/标量查询走真实 SQLite 语义；转义与 SQL 拼接遵循 AOSP 口径。
 */
public class DatabaseUtils {
    public static final int STATEMENT_SELECT = 1;
    public static final int STATEMENT_UPDATE = 2;
    public static final int STATEMENT_ATTACH = 3;
    public static final int STATEMENT_DETACH = 4;
    public static final int STATEMENT_BEGIN = 5;
    public static final int STATEMENT_COMMIT = 6;
    public static final int STATEMENT_ABORT = 7;
    public static final int STATEMENT_PRAGMA = 8;
    public static final int STATEMENT_DDL = 9;
    public static final int STATEMENT_UNPREPARED = 10;
    public static final int STATEMENT_OTHER = 99;

    /** AOSP 公开签名：按 SQL 前缀判断语句类型。 */
    public static int getSqlStatementType(String sql) {
        if (sql == null) return STATEMENT_OTHER;
        String s = sql.trim();
        if (s.length() >= 4 && s.regionMatches(true, 0, "SELE", 0, 4)) return STATEMENT_SELECT;
        if (s.length() >= 4 && s.regionMatches(true, 0, "WITH", 0, 4)) return STATEMENT_SELECT;
        if (s.length() >= 6 && s.regionMatches(true, 0, "UPDATE", 0, 6)) return STATEMENT_UPDATE;
        if (s.length() >= 6 && s.regionMatches(true, 0, "INSERT", 0, 6)) return STATEMENT_UPDATE;
        if (s.length() >= 7 && s.regionMatches(true, 0, "REPLACE", 0, 7)) return STATEMENT_UPDATE;
        if (s.length() >= 6 && s.regionMatches(true, 0, "DELETE", 0, 6)) return STATEMENT_UPDATE;
        if (s.length() >= 6 && s.regionMatches(true, 0, "ATTACH", 0, 6)) return STATEMENT_ATTACH;
        if (s.length() >= 6 && s.regionMatches(true, 0, "DETACH", 0, 6)) return STATEMENT_DETACH;
        if (s.length() >= 5 && s.regionMatches(true, 0, "BEGIN", 0, 5)) return STATEMENT_BEGIN;
        if (s.length() >= 6 && s.regionMatches(true, 0, "COMMIT", 0, 6)) return STATEMENT_COMMIT;
        if (s.length() >= 5 && s.regionMatches(true, 0, "ABORT", 0, 5)) return STATEMENT_ABORT;
        if (s.length() >= 6 && s.regionMatches(true, 0, "PRAGMA", 0, 6)) return STATEMENT_PRAGMA;
        if (s.length() >= 6 && s.regionMatches(true, 0, "CREATE", 0, 6)) return STATEMENT_DDL;
        if (s.length() >= 4 && s.regionMatches(true, 0, "DROP", 0, 4)) return STATEMENT_DDL;
        if (s.length() >= 5 && s.regionMatches(true, 0, "ALTER", 0, 5)) return STATEMENT_DDL;
        return STATEMENT_OTHER;
    }

    public static long queryNumEntries(SQLiteDatabase db, String table) {
        return queryNumEntries(db, table, null, null);
    }

    public static long queryNumEntries(SQLiteDatabase db, String table, String selection) {
        return queryNumEntries(db, table, selection, null);
    }

    public static long queryNumEntries(SQLiteDatabase db, String table, String selection,
            String[] selectionArgs) {
        String sql = "SELECT COUNT(*) FROM " + table
                + (!isEmpty(selection) ? " WHERE " + selection : "");
        return longForQuery(db, sql, selectionArgs);
    }

    public static long longForQuery(SQLiteDatabase db, String query, String[] selectionArgs) {
        Cursor cursor = db.rawQuery(query, selectionArgs);
        try {
            if (cursor != null && cursor.moveToFirst()) {
                return cursor.getLong(0);
            }
            return 0L;
        } finally {
            if (cursor != null) cursor.close();
        }
    }

    public static String stringForQuery(SQLiteDatabase db, String query, String[] selectionArgs) {
        Cursor cursor = db.rawQuery(query, selectionArgs);
        try {
            if (cursor != null && cursor.moveToFirst()) {
                return cursor.getString(0);
            }
            return null;
        } finally {
            if (cursor != null) cursor.close();
        }
    }

    public static String sqlEscapeString(String value) {
        StringBuilder sb = new StringBuilder();
        appendEscapedSQLString(sb, value);
        return sb.toString();
    }

    public static void appendEscapedSQLString(StringBuilder sb, String sqlString) {
        if (sb == null || sqlString == null) return;
        sb.append('\'');
        for (int i = 0; i < sqlString.length(); i++) {
            char c = sqlString.charAt(i);
            if (c == '\'') sb.append('\'');
            sb.append(c);
        }
        sb.append('\'');
    }

    public static String concatenateWhere(String a, String b) {
        if (isEmpty(a)) return b;
        if (isEmpty(b)) return a;
        return "(" + a + ") AND (" + b + ")";
    }

    public static String[] appendSelectionArgs(String[] originalValues, String[] newValues) {
        if (originalValues == null || originalValues.length == 0) return newValues;
        if (newValues == null || newValues.length == 0) return originalValues;
        String[] result = new String[originalValues.length + newValues.length];
        System.arraycopy(originalValues, 0, result, 0, originalValues.length);
        System.arraycopy(newValues, 0, result, originalValues.length, newValues.length);
        return result;
    }

    private static boolean isEmpty(CharSequence s) {
        return s == null || s.length() == 0;
    }

    public static void cursorRowToContentValues(Cursor cursor, ContentValues values) {
        if (cursor == null || values == null) return;
        String[] columns = cursor.getColumnNames();
        if (columns == null) return;
        for (int i = 0; i < columns.length; i++) {
            values.put(columns[i], cursor.getString(i));
        }
    }

    public static void dumpCursor(Cursor cursor) {
        dumpCursor(cursor, new StringBuilder());
    }

    public static void dumpCursor(Cursor cursor, StringBuilder sb) {
        if (sb == null) return;
        sb.append(">>>>> Dumping cursor ").append(cursor).append('\n');
        if (cursor != null) {
            int start = cursor.getPosition();
            try {
                if (cursor.moveToFirst()) {
                    do {
                        dumpCurrentRow(cursor, sb);
                    } while (cursor.moveToNext());
                }
            } finally {
                cursor.moveToPosition(start);
            }
        }
        sb.append("<<<<<\n");
    }

    public static String dumpCursorToString(Cursor cursor) {
        StringBuilder sb = new StringBuilder();
        dumpCursor(cursor, sb);
        return sb.toString();
    }

    public static void dumpCurrentRow(Cursor cursor, StringBuilder sb) {
        if (cursor == null || sb == null) return;
        String[] cols = cursor.getColumnNames();
        sb.append("{");
        if (cols != null) {
            for (int i = 0; i < cols.length; i++) {
                if (i > 0) sb.append(", ");
                sb.append(cols[i]).append('=').append(cursor.getString(i));
            }
        }
        sb.append("}\n");
    }
}
