package android.opengl;

/**
 * Guest 侧 android.opengl.GLDebugHelper（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class GLDebugHelper {

    public static final int CONFIG_CHECK_GL_ERROR = 1;
    public static final int CONFIG_CHECK_THREAD = 2;
    public static final int CONFIG_LOG_ARGUMENT_NAMES = 4;
    public static final int ERROR_WRONG_THREAD = 28672;

    public GLDebugHelper() {
    }

    public static javax.microedition.khronos.opengles.GL wrap(javax.microedition.khronos.opengles.GL a0, int a1, java.io.Writer a2) {
        return null;
    }

    public static javax.microedition.khronos.egl.EGL wrap(javax.microedition.khronos.egl.EGL a0, int a1, java.io.Writer a2) {
        return null;
    }
}
