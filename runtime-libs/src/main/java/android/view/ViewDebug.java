package android.view;

import android.util.Log;

import java.lang.annotation.ElementType;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.lang.annotation.Target;
import java.lang.reflect.Field;
import java.util.Arrays;

/** Runtime reflection helpers used by View hierarchy debugging tools. */
public class ViewDebug {
    public static final boolean TRACE_HIERARCHY = false;
    public static final boolean TRACE_RECYCLER = false;

    @Retention(RetentionPolicy.RUNTIME)
    @Target(ElementType.METHOD)
    public @interface CapturedViewProperty {
        boolean retrieveReturn() default true;
    }

    @Retention(RetentionPolicy.RUNTIME)
    @Target({ElementType.FIELD, ElementType.METHOD})
    public @interface ExportedProperty {
        boolean resolveId() default false;
        IntToString[] mapping() default {};
        IntToString[] indexMapping() default {};
        FlagToString[] flagMapping() default {};
        boolean deepExport() default false;
        String prefix() default "";
        String category() default "";
        boolean formatToHexString() default false;
        boolean hasAdjacentMapping() default false;
    }

    @Retention(RetentionPolicy.RUNTIME)
    @Target({})
    public @interface FlagToString {
        int mask();
        int equals();
        String name();
        boolean outputIf() default true;
    }

    @Retention(RetentionPolicy.RUNTIME)
    @Target({})
    public @interface IntToString {
        int from();
        String to();
    }

    public enum HierarchyTraceType {
        INVALIDATE, INVALIDATE_CHILD, INVALIDATE_CHILD_IN_PARENT,
        REQUEST_LAYOUT, ON_MEASURE, ON_LAYOUT, DRAW, BUILD_CACHE
    }

    public enum RecyclerTraceType {
        NEW_VIEW, BIND_VIEW, RECYCLE_FROM_ACTIVE_HEAP, RECYCLE_FROM_SCRAP_HEAP,
        MOVE_TO_SCRAP_HEAP, MOVE_FROM_ACTIVE_TO_SCRAP_HEAP
    }

    public ViewDebug() { }

    public static void dumpCapturedView(String tag, Object view) {
        if (view == null) {
            Log.d(tag, "null");
            return;
        }
        Log.d(tag, "Captured " + view.getClass().getName());
        for (Field field : view.getClass().getDeclaredFields()) {
            try {
                field.setAccessible(true);
                Object value = field.get(view);
                if (value instanceof int[]) {
                    Log.d(tag, field.getName() + '=' + Arrays.toString((int[]) value));
                } else {
                    Log.d(tag, field.getName() + '=' + value);
                }
            } catch (Throwable failure) {
                Log.d(tag, field.getName() + "=<inaccessible>");
            }
        }
    }

    public static void startHierarchyTracing(String prefix, View view) {
        Log.i("ViewDebug", "start hierarchy tracing " + prefix + " " + view);
    }
    public static void startRecyclerTracing(String prefix, View view) {
        Log.i("ViewDebug", "start recycler tracing " + prefix + " " + view);
    }
    public static void stopHierarchyTracing() {
        Log.i("ViewDebug", "stop hierarchy tracing");
    }
    public static void stopRecyclerTracing() {
        Log.i("ViewDebug", "stop recycler tracing");
    }
    public static void trace(View view, HierarchyTraceType type) {
        Log.d("ViewDebug", type + " " + view);
    }
    public static void trace(View view, RecyclerTraceType type, int... parameters) {
        Log.d("ViewDebug", type + " " + Arrays.toString(parameters) + " " + view);
    }
}
