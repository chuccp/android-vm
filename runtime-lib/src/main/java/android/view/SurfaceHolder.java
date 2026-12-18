package android.view;

/**
 * Guest 侧 android.view.SurfaceHolder（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface SurfaceHolder {

    public static final int SURFACE_TYPE_GPU = 2;
    public static final int SURFACE_TYPE_HARDWARE = 1;
    public static final int SURFACE_TYPE_NORMAL = 0;
    public static final int SURFACE_TYPE_PUSH_BUFFERS = 3;

    default void addCallback(android.view.SurfaceHolder.Callback a0) {
    }

    default void removeCallback(android.view.SurfaceHolder.Callback a0) {
    }

    default boolean isCreating() {
        return false;
    }

    default void setType(int a0) {
    }

    default void setFixedSize(int a0, int a1) {
    }

    default void setSizeFromLayout() {
    }

    default void setFormat(int a0) {
    }

    default void setKeepScreenOn(boolean a0) {
    }

    default android.graphics.Canvas lockCanvas() {
        return null;
    }

    default android.graphics.Canvas lockCanvas(android.graphics.Rect a0) {
        return null;
    }

    default android.graphics.Canvas lockHardwareCanvas() {
        return null;
    }

    default void unlockCanvasAndPost(android.graphics.Canvas a0) {
    }

    default android.graphics.Rect getSurfaceFrame() {
        return null;
    }

    default android.view.Surface getSurface() {
        return null;
    }

    public class BadSurfaceTypeException extends java.lang.RuntimeException {

        public BadSurfaceTypeException() {
        }

        public BadSurfaceTypeException(java.lang.String a0) {
        }
    }

    public interface Callback {

        default void surfaceCreated(android.view.SurfaceHolder a0) {
        }

        default void surfaceChanged(android.view.SurfaceHolder a0, int a1, int a2, int a3) {
        }

        default void surfaceDestroyed(android.view.SurfaceHolder a0) {
        }
    }

    public interface Callback2 extends android.view.SurfaceHolder.Callback {

        default void surfaceRedrawNeeded(android.view.SurfaceHolder a0) {
        }

        default void surfaceRedrawNeededAsync(android.view.SurfaceHolder a0, java.lang.Runnable a1) {
        }
    }
}
