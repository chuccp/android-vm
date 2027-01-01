package javax.microedition.khronos.egl;

import javax.microedition.khronos.opengles.GL;

/**
 * Guest 侧 EGL10 入口实现。
 *
 * <p>宿主显示链路由 EGL14 原生桥承担；旧版 EGL10 接口仅用于兼容按
 * {@link EGLContext#getEGL()} 探测/初始化离屏渲染上下文的调用方。此处在无
 * EGL10 原生后端时保持 AOSP 对象模型（默认显示对象非空、初始化失败时返回
 * false 并维持 EGL_SUCCESS 错误码），让调用方走正常的失败回退分支而不是
 * 在空接收者上崩溃。
 */
public final class VmEgl10 implements EGL10 {
    private static final VmEgl10 INSTANCE = new VmEgl10();
    private static final EGLDisplay DEFAULT_DISPLAY = new EglDisplayImpl();
    private static final EGLContext NO_CONTEXT = new EglContextImpl();

    private VmEgl10() {
    }

    public static EGL getInstance() {
        return INSTANCE;
    }

    private static final class EglDisplayImpl extends EGLDisplay {
    }

    private static final class EglSurfaceImpl extends EGLSurface {
    }

    private static final class EglConfigImpl extends EGLConfig {
    }

    private static final class EglContextImpl extends EGLContext {
        @Override
        public GL getGL() {
            return null;
        }
    }

    @Override
    public boolean eglChooseConfig(EGLDisplay display, int[] attribList,
                                   EGLConfig[] configs, int configSize, int[] numConfig) {
        if (numConfig != null && numConfig.length > 0) {
            numConfig[0] = 0;
        }
        return false;
    }

    @Override
    public boolean eglCopyBuffers(EGLDisplay display, EGLSurface surface, Object nativePixmap) {
        return false;
    }

    @Override
    public EGLContext eglCreateContext(EGLDisplay display, EGLConfig config,
                                       EGLContext shareContext, int[] attribList) {
        return NO_CONTEXT;
    }

    @Override
    public EGLSurface eglCreatePbufferSurface(EGLDisplay display, EGLConfig config,
                                              int[] attribList) {
        return null;
    }

    @Override
    public EGLSurface eglCreatePixmapSurface(EGLDisplay display, EGLConfig config,
                                             Object nativePixmap, int[] attribList) {
        return null;
    }

    @Override
    public EGLSurface eglCreateWindowSurface(EGLDisplay display, EGLConfig config,
                                             Object nativeWindow, int[] attribList) {
        return null;
    }

    @Override
    public boolean eglDestroyContext(EGLDisplay display, EGLContext context) {
        return false;
    }

    @Override
    public boolean eglDestroySurface(EGLDisplay display, EGLSurface surface) {
        return false;
    }

    @Override
    public boolean eglGetConfigAttrib(EGLDisplay display, EGLConfig config, int attribute,
                                      int[] value) {
        return false;
    }

    @Override
    public boolean eglGetConfigs(EGLDisplay display, EGLConfig[] configs, int configSize,
                                 int[] numConfig) {
        if (numConfig != null && numConfig.length > 0) {
            numConfig[0] = 0;
        }
        return false;
    }

    @Override
    public EGLContext eglGetCurrentContext() {
        return NO_CONTEXT;
    }

    @Override
    public EGLDisplay eglGetCurrentDisplay() {
        return null;
    }

    @Override
    public EGLSurface eglGetCurrentSurface(int readdraw) {
        return null;
    }

    @Override
    public EGLDisplay eglGetDisplay(Object nativeDisplay) {
        return DEFAULT_DISPLAY;
    }

    @Override
    public int eglGetError() {
        return EGL_SUCCESS;
    }

    @Override
    public boolean eglInitialize(EGLDisplay display, int[] major_minor) {
        if (major_minor != null && major_minor.length >= 2) {
            major_minor[0] = 1;
            major_minor[1] = 4;
        }
        return false;
    }

    @Override
    public boolean eglMakeCurrent(EGLDisplay display, EGLSurface draw, EGLSurface read,
                                  EGLContext context) {
        return false;
    }

    @Override
    public boolean eglQueryContext(EGLDisplay display, EGLContext context, int attribute,
                                   int[] value) {
        return false;
    }

    @Override
    public String eglQueryString(EGLDisplay display, int name) {
        if (name == EGL_VENDOR) {
            return "NestVM";
        }
        if (name == EGL_VERSION) {
            return "1.4 NestVM";
        }
        if (name == EGL_EXTENSIONS) {
            return "";
        }
        return null;
    }

    @Override
    public boolean eglQuerySurface(EGLDisplay display, EGLSurface surface, int attribute,
                                   int[] value) {
        return false;
    }

    @Override
    public boolean eglSwapBuffers(EGLDisplay display, EGLSurface surface) {
        return false;
    }

    @Override
    public boolean eglTerminate(EGLDisplay display) {
        return false;
    }

    @Override
    public boolean eglWaitGL() {
        return false;
    }

    @Override
    public boolean eglWaitNative(int engine, Object bindTarget) {
        return false;
    }
}
