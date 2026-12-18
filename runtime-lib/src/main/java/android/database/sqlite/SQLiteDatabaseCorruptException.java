package android.database.sqlite;

/**
 * Guest 侧 android.database.sqlite.SQLiteDatabaseCorruptException（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class SQLiteDatabaseCorruptException extends android.database.sqlite.SQLiteException {

    public SQLiteDatabaseCorruptException() {
    }

    public SQLiteDatabaseCorruptException(java.lang.String a0) {
    }
}
