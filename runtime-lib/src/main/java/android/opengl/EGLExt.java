package android.opengl;

/**
 * Guest 侧 android.opengl.EGLExt（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class EGLExt {

    public static final int EGL_CONTEXT_FLAGS_KHR = 12540;
    public static final int EGL_CONTEXT_MAJOR_VERSION_KHR = 12440;
    public static final int EGL_CONTEXT_MINOR_VERSION_KHR = 12539;
    public static final int EGL_NO_NATIVE_FENCE_FD_ANDROID = -1;
    public static final int EGL_OPENGL_ES3_BIT_KHR = 64;
    public static final int EGL_RECORDABLE_ANDROID = 12610;
    public static final int EGL_SYNC_NATIVE_FENCE_ANDROID = 12612;
    public static final int EGL_SYNC_NATIVE_FENCE_FD_ANDROID = 12613;
    public static final int EGL_SYNC_NATIVE_FENCE_SIGNALED_ANDROID = 12614;

    public EGLExt() {
    }

    public static android.hardware.SyncFence eglDupNativeFenceFDANDROID(android.opengl.EGLDisplay a0, android.opengl.EGLSync a1) {
        return null;
    }

    public static boolean eglPresentationTimeANDROID(android.opengl.EGLDisplay a0, android.opengl.EGLSurface a1, long a2) {
        return false;
    }
}
