package android.database.sqlite;

import android.database.Cursor;
import java.util.Map;

public class SQLiteQueryBuilder {
    private String mTables = "";
    private final java.util.HashMap<String, String> mProjectionMap = new java.util.HashMap<>();
    private boolean mStrict;

    public SQLiteQueryBuilder() {}
    public void setTables(String inTables) { mTables = inTables == null ? "" : inTables; }
    public void setProjectionMap(Map<String, String> columnMap) {
        mProjectionMap.clear();
        if (columnMap != null) mProjectionMap.putAll(columnMap);
    }
    public void setStrict(boolean flag) { mStrict = flag; }
    public String getTables() { return mTables; }

    public static String buildQueryString(boolean distinct, String tables,
            String[] columns, String where, String groupBy, String having,
            String orderBy, String limit) {
        if (tables == null || tables.length() == 0) {
            throw new IllegalArgumentException("Empty tables parameter");
        }
        StringBuilder sql = new StringBuilder(256);
        sql.append("SELECT ");
        if (distinct) sql.append("DISTINCT ");
        if (columns != null && columns.length > 0) {
            for (int i = 0; i < columns.length; i++) {
                if (i > 0) sql.append(", ");
                sql.append(columns[i]);
            }
        } else {
            sql.append("*");
        }
        sql.append(" FROM ").append(tables);
        if (where != null && where.length() > 0) {
            sql.append(" WHERE ").append(where);
        }
        if (groupBy != null && groupBy.length() > 0) {
            sql.append(" GROUP BY ").append(groupBy);
            if (having != null && having.length() > 0) {
                sql.append(" HAVING ").append(having);
            }
        }
        if (orderBy != null && orderBy.length() > 0) {
            sql.append(" ORDER BY ").append(orderBy);
        }
        if (limit != null && limit.length() > 0) {
            sql.append(" LIMIT ").append(limit);
        }
        return sql.toString();
    }

    public static String buildQueryString(String tables, String[] columns,
            String where, String groupBy, String having, String orderBy,
            String limit) {
        return buildQueryString(false, tables, columns, where, groupBy, having,
                orderBy, limit);
    }

    public Cursor query(SQLiteDatabase db, String[] projectionIn, String selection,
                        String[] selectionArgs, String groupBy, String having, String sortOrder) {
        return db.query(mTables, projectionIn, selection, selectionArgs, groupBy, having, sortOrder);
    }
}
