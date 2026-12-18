package android.database;

/**
 * Guest 侧 android.database.CrossProcessCursor（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface CrossProcessCursor extends android.database.Cursor {

    default android.database.CursorWindow getWindow() {
        return null;
    }

    default void fillWindow(int a0, android.database.CursorWindow a1) {
    }

    default boolean onMove(int a0, int a1) {
        return false;
    }
}
