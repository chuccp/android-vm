package android.view;

/**
 * Guest 侧 android.view.ViewDebug（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ViewDebug {

    public static final boolean TRACE_HIERARCHY = false;
    public static final boolean TRACE_RECYCLER = false;

    public ViewDebug() {
    }

    public static void trace(android.view.View a0, android.view.ViewDebug.RecyclerTraceType a1, int[] a2) {
    }

    public static void startRecyclerTracing(java.lang.String a0, android.view.View a1) {
    }

    public static void stopRecyclerTracing() {
    }

    public static void trace(android.view.View a0, android.view.ViewDebug.HierarchyTraceType a1) {
    }

    public static void startHierarchyTracing(java.lang.String a0, android.view.View a1) {
    }

    public static void stopHierarchyTracing() {
    }

    public static void dumpCapturedView(java.lang.String a0, java.lang.Object a1) {
    }

    public interface CapturedViewProperty extends java.lang.annotation.Annotation {

        default boolean retrieveReturn() {
            return false;
        }
    }

    public interface ExportedProperty extends java.lang.annotation.Annotation {

        default boolean resolveId() {
            return false;
        }

        default android.view.ViewDebug.IntToString[] mapping() {
            return null;
        }

        default android.view.ViewDebug.IntToString[] indexMapping() {
            return null;
        }

        default android.view.ViewDebug.FlagToString[] flagMapping() {
            return null;
        }

        default boolean deepExport() {
            return false;
        }

        default java.lang.String prefix() {
            return null;
        }

        default java.lang.String category() {
            return null;
        }

        default boolean formatToHexString() {
            return false;
        }

        default boolean hasAdjacentMapping() {
            return false;
        }
    }

    public interface FlagToString extends java.lang.annotation.Annotation {

        default int mask() {
            return 0;
        }

        default int equals() {
            return 0;
        }

        default java.lang.String name() {
            return null;
        }

        default boolean outputIf() {
            return false;
        }
    }

    public enum HierarchyTraceType {

        INVALIDATE, INVALIDATE_CHILD, INVALIDATE_CHILD_IN_PARENT, REQUEST_LAYOUT, ON_LAYOUT, ON_MEASURE, DRAW, BUILD_CACHE;


    }

    public interface IntToString extends java.lang.annotation.Annotation {

        default int from() {
            return 0;
        }

        default java.lang.String to() {
            return null;
        }
    }

    public enum RecyclerTraceType {

        NEW_VIEW, BIND_VIEW, RECYCLE_FROM_ACTIVE_HEAP, RECYCLE_FROM_SCRAP_HEAP, MOVE_TO_SCRAP_HEAP, MOVE_FROM_ACTIVE_TO_SCRAP_HEAP;


    }
}
