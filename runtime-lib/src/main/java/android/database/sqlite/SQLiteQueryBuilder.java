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

    public Cursor query(SQLiteDatabase db, String[] projectionIn, String selection,
                        String[] selectionArgs, String groupBy, String having, String sortOrder) {
        return db.query(mTables, projectionIn, selection, selectionArgs, groupBy, having, sortOrder);
    }
}
