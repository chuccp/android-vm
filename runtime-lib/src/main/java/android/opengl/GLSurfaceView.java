package android.opengl;

/**
 * Guest 侧 android.opengl.GLSurfaceView（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class GLSurfaceView extends android.view.SurfaceView implements android.view.SurfaceHolder.Callback2 {

    public static final int DEBUG_CHECK_GL_ERROR = 1;
    public static final int DEBUG_LOG_GL_CALLS = 2;
    public static final int RENDERMODE_CONTINUOUSLY = 1;
    public static final int RENDERMODE_WHEN_DIRTY = 0;

    GLSurfaceView() {
        super((android.content.Context) null);
    }

    GLSurfaceView(android.content.Context a0) {
        super(a0);
    }

    GLSurfaceView(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0);
    }

    public void finalize() {
    }

    public void setGLWrapper(android.opengl.GLSurfaceView.GLWrapper a0) {
    }

    public void setDebugFlags(int a0) {
    }

    public int getDebugFlags() {
        return 0;
    }

    public void setPreserveEGLContextOnPause(boolean a0) {
    }

    public boolean getPreserveEGLContextOnPause() {
        return false;
    }

    public void setRenderer(android.opengl.GLSurfaceView.Renderer a0) {
    }

    public void setEGLContextFactory(android.opengl.GLSurfaceView.EGLContextFactory a0) {
    }

    public void setEGLWindowSurfaceFactory(android.opengl.GLSurfaceView.EGLWindowSurfaceFactory a0) {
    }

    public void setEGLConfigChooser(android.opengl.GLSurfaceView.EGLConfigChooser a0) {
    }

    public void setEGLConfigChooser(boolean a0) {
    }

    public void setEGLConfigChooser(int a0, int a1, int a2, int a3, int a4, int a5) {
    }

    public void setEGLContextClientVersion(int a0) {
    }

    public void setRenderMode(int a0) {
    }

    public int getRenderMode() {
        return 0;
    }

    public void requestRender() {
    }

    public void surfaceCreated(android.view.SurfaceHolder a0) {
    }

    public void surfaceDestroyed(android.view.SurfaceHolder a0) {
    }

    public void surfaceChanged(android.view.SurfaceHolder a0, int a1, int a2, int a3) {
    }

    public void surfaceRedrawNeededAsync(android.view.SurfaceHolder a0, java.lang.Runnable a1) {
    }

    public void surfaceRedrawNeeded(android.view.SurfaceHolder a0) {
    }

    public void onPause() {
    }

    public void onResume() {
    }

    public void queueEvent(java.lang.Runnable a0) {
    }

    public void onAttachedToWindow() {
    }

    public void onDetachedFromWindow() {
    }

    public interface EGLConfigChooser {

        default javax.microedition.khronos.egl.EGLConfig chooseConfig(javax.microedition.khronos.egl.EGL10 a0, javax.microedition.khronos.egl.EGLDisplay a1) {
            return null;
        }
    }

    public interface EGLContextFactory {

        default javax.microedition.khronos.egl.EGLContext createContext(javax.microedition.khronos.egl.EGL10 a0, javax.microedition.khronos.egl.EGLDisplay a1, javax.microedition.khronos.egl.EGLConfig a2) {
            return null;
        }

        default void destroyContext(javax.microedition.khronos.egl.EGL10 a0, javax.microedition.khronos.egl.EGLDisplay a1, javax.microedition.khronos.egl.EGLContext a2) {
        }
    }

    public interface EGLWindowSurfaceFactory {

        default javax.microedition.khronos.egl.EGLSurface createWindowSurface(javax.microedition.khronos.egl.EGL10 a0, javax.microedition.khronos.egl.EGLDisplay a1, javax.microedition.khronos.egl.EGLConfig a2, java.lang.Object a3) {
            return null;
        }

        default void destroySurface(javax.microedition.khronos.egl.EGL10 a0, javax.microedition.khronos.egl.EGLDisplay a1, javax.microedition.khronos.egl.EGLSurface a2) {
        }
    }

    public interface GLWrapper {

        default javax.microedition.khronos.opengles.GL wrap(javax.microedition.khronos.opengles.GL a0) {
            return null;
        }
    }

    public interface Renderer {

        default void onSurfaceCreated(javax.microedition.khronos.opengles.GL10 a0, javax.microedition.khronos.egl.EGLConfig a1) {
        }

        default void onSurfaceChanged(javax.microedition.khronos.opengles.GL10 a0, int a1, int a2) {
        }

        default void onDrawFrame(javax.microedition.khronos.opengles.GL10 a0) {
        }
    }
}
