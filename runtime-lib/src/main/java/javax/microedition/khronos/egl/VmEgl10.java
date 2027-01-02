package javax.microedition.khronos.egl;

/**
 * Guest 侧 EGL10 入口实现。
 *
 * <p>桥接到 android.opengl.EGL14 原生桥：旧版 EGL10 接口按句柄包装真实
 * EGLDisplay/EGLConfig/EGLSurface/EGLContext，使仍使用 {@code EGLContext.getEGL()}
 * 的调用方能够创建真实的离屏 GLES 上下文，而不是固定失败。
 */
public final class VmEgl10 implements EGL10 {
    private static final VmEgl10 INSTANCE = new VmEgl10();

    private VmEgl10() {}

    public static EGL getInstance() {
        return INSTANCE;
    }

    private static final class EglDisplayImpl extends EGLDisplay {
        final android.opengl.EGLDisplay handle;
        EglDisplayImpl(android.opengl.EGLDisplay handle) { this.handle = handle; }
        private String id() { return handle == null ? "0" : String.valueOf(handle); }
        @Override public boolean equals(Object o) {
            return o instanceof EglDisplayImpl && ((EglDisplayImpl) o).id().equals(id());
        }
        @Override public int hashCode() { return id().hashCode(); }
        @Override public String toString() {
            return "EGLDisplayImpl(" + id() + ")";
        }
    }

    private static final class EglSurfaceImpl extends EGLSurface {
        final android.opengl.EGLSurface handle;
        EglSurfaceImpl(android.opengl.EGLSurface handle) { this.handle = handle; }
        private String id() { return handle == null ? "0" : String.valueOf(handle); }
        @Override public boolean equals(Object o) {
            return o instanceof EglSurfaceImpl && ((EglSurfaceImpl) o).id().equals(id());
        }
        @Override public int hashCode() { return id().hashCode(); }
        @Override public String toString() {
            return "EGLSurfaceImpl(" + id() + ")";
        }
    }

    private static final class EglConfigImpl extends EGLConfig {
        final android.opengl.EGLConfig handle;
        EglConfigImpl(android.opengl.EGLConfig handle) { this.handle = handle; }
        private String id() { return handle == null ? "0" : String.valueOf(handle); }
        @Override public boolean equals(Object o) {
            return o instanceof EglConfigImpl && ((EglConfigImpl) o).id().equals(id());
        }
        @Override public int hashCode() { return id().hashCode(); }
        @Override public String toString() {
            return "EGLConfigImpl(" + id() + ")";
        }
    }

    private static final class EglContextImpl extends EGLContext {
        final android.opengl.EGLContext handle;
        EglContextImpl(android.opengl.EGLContext handle) { this.handle = handle; }
        private String id() { return handle == null ? "0" : String.valueOf(handle); }
        @Override public boolean equals(Object o) {
            return o instanceof EglContextImpl && ((EglContextImpl) o).id().equals(id());
        }
        @Override public int hashCode() { return id().hashCode(); }
        @Override public String toString() {
            return "EGLContextImpl(" + id() + ")";
        }

        @Override
        public javax.microedition.khronos.opengles.GL getGL() {
            return VmEglBridge.createGL();
        }
    }

    private static EglDisplayImpl wrap(EGLDisplay display) {
        if (!(display instanceof EglDisplayImpl)) return null;
        return (EglDisplayImpl) display;
    }

    private static EglConfigImpl wrap(EGLConfig config) {
        if (!(config instanceof EglConfigImpl)) return null;
        return (EglConfigImpl) config;
    }

    private static EglSurfaceImpl wrap(EGLSurface surface) {
        if (!(surface instanceof EglSurfaceImpl)) return null;
        return (EglSurfaceImpl) surface;
    }

    private static EglContextImpl wrap(EGLContext context) {
        if (!(context instanceof EglContextImpl)) return null;
        return (EglContextImpl) context;
    }

    @Override
    public boolean eglChooseConfig(EGLDisplay display, int[] attribList,
                                   EGLConfig[] configs, int configSize, int[] numConfig) {
        EglDisplayImpl d = wrap(display);
        if (d == null || numConfig == null || numConfig.length == 0) return false;
        android.opengl.EGLConfig[] nativeConfigs =
                new android.opengl.EGLConfig[Math.max(configSize, 0)];
        boolean ok = android.opengl.EGL14.eglChooseConfig(d.handle, attribList, 0,
                nativeConfigs, 0, configSize, numConfig, 0);
        if (ok && configs != null) {
            int count = Math.min(numConfig[0], configs.length);
            for (int i = 0; i < count; i++) {
                configs[i] = nativeConfigs[i] != null
                        ? new EglConfigImpl(nativeConfigs[i]) : null;
            }
        }
        return ok;
    }

    @Override
    public boolean eglCopyBuffers(EGLDisplay display, EGLSurface surface, Object nativePixmap) {
        return false;
    }

    @Override
    public EGLContext eglCreateContext(EGLDisplay display, EGLConfig config,
                                       EGLContext shareContext, int[] attribList) {
        EglDisplayImpl d = wrap(display);
        EglConfigImpl c = wrap(config);
        EglContextImpl share = wrap(shareContext);
        if (d == null || c == null) return EGL10.EGL_NO_CONTEXT;
        android.opengl.EGLContext nativeContext = android.opengl.EGL14.eglCreateContext(
                d.handle, c.handle, share != null ? share.handle : null, attribList, 0);
        if (nativeContext == null) return EGL10.EGL_NO_CONTEXT;
        return new EglContextImpl(nativeContext);
    }

    @Override
    public EGLSurface eglCreatePbufferSurface(EGLDisplay display, EGLConfig config,
                                              int[] attribList) {
        EglDisplayImpl d = wrap(display);
        EglConfigImpl c = wrap(config);
        if (d == null || c == null) return EGL10.EGL_NO_SURFACE;
        android.opengl.EGLSurface nativeSurface = android.opengl.EGL14.eglCreatePbufferSurface(
                d.handle, c.handle, attribList, 0);
        if (nativeSurface == null) return EGL10.EGL_NO_SURFACE;
        return new EglSurfaceImpl(nativeSurface);
    }

    @Override
    public EGLSurface eglCreatePixmapSurface(EGLDisplay display, EGLConfig config,
                                             Object nativePixmap, int[] attribList) {
        return EGL10.EGL_NO_SURFACE;
    }

    @Override
    public EGLSurface eglCreateWindowSurface(EGLDisplay display, EGLConfig config,
                                             Object nativeWindow, int[] attribList) {
        EglDisplayImpl d = wrap(display);
        EglConfigImpl c = wrap(config);
        if (d == null || c == null) return EGL10.EGL_NO_SURFACE;
        android.opengl.EGLSurface nativeSurface = android.opengl.EGL14.eglCreateWindowSurface(
                d.handle, c.handle, nativeWindow, attribList, 0);
        if (nativeSurface == null) return EGL10.EGL_NO_SURFACE;
        return new EglSurfaceImpl(nativeSurface);
    }

    @Override
    public boolean eglDestroyContext(EGLDisplay display, EGLContext context) {
        EglDisplayImpl d = wrap(display);
        EglContextImpl c = wrap(context);
        if (d == null || c == null) return false;
        return android.opengl.EGL14.eglDestroyContext(d.handle, c.handle);
    }

    @Override
    public boolean eglDestroySurface(EGLDisplay display, EGLSurface surface) {
        EglDisplayImpl d = wrap(display);
        EglSurfaceImpl s = wrap(surface);
        if (d == null || s == null) return false;
        return android.opengl.EGL14.eglDestroySurface(d.handle, s.handle);
    }

    @Override
    public boolean eglGetConfigAttrib(EGLDisplay display, EGLConfig config, int attribute,
                                      int[] value) {
        EglDisplayImpl d = wrap(display);
        EglConfigImpl c = wrap(config);
        if (d == null || c == null || value == null || value.length == 0) return false;
        return android.opengl.EGL14.eglGetConfigAttrib(d.handle, c.handle, attribute, value, 0);
    }

    @Override
    public boolean eglGetConfigs(EGLDisplay display, EGLConfig[] configs, int configSize,
                                 int[] numConfig) {
        EglDisplayImpl d = wrap(display);
        if (d == null || numConfig == null || numConfig.length == 0) return false;
        android.opengl.EGLConfig[] nativeConfigs =
                new android.opengl.EGLConfig[Math.max(configSize, 0)];
        boolean ok = android.opengl.EGL14.eglGetConfigs(
                d.handle, nativeConfigs, 0, configSize, numConfig, 0);
        if (ok && configs != null) {
            int count = Math.min(numConfig[0], configs.length);
            for (int i = 0; i < count; i++) {
                configs[i] = nativeConfigs[i] != null
                        ? new EglConfigImpl(nativeConfigs[i]) : null;
            }
        }
        return ok;
    }

    @Override
    public EGLContext eglGetCurrentContext() {
        android.opengl.EGLContext handle = android.opengl.EGL14.eglGetCurrentContext();
        if (handle == null) return EGL10.EGL_NO_CONTEXT;
        return new EglContextImpl(handle);
    }

    @Override
    public EGLDisplay eglGetCurrentDisplay() {
        android.opengl.EGLDisplay handle = android.opengl.EGL14.eglGetCurrentDisplay();
        if (handle == null) return EGL10.EGL_NO_DISPLAY;
        return new EglDisplayImpl(handle);
    }

    @Override
    public EGLSurface eglGetCurrentSurface(int readdraw) {
        android.opengl.EGLSurface handle = android.opengl.EGL14.eglGetCurrentSurface(readdraw);
        if (handle == null) return EGL10.EGL_NO_SURFACE;
        return new EglSurfaceImpl(handle);
    }

    @Override
    public EGLDisplay eglGetDisplay(Object nativeDisplay) {
        int displayId = nativeDisplay instanceof Number ? ((Number) nativeDisplay).intValue() : 0;
        android.opengl.EGLDisplay handle = android.opengl.EGL14.eglGetDisplay(displayId);
        if (handle == null) return EGL10.EGL_NO_DISPLAY;
        return new EglDisplayImpl(handle);
    }

    @Override
    public int eglGetError() {
        return android.opengl.EGL14.eglGetError();
    }

    @Override
    public boolean eglInitialize(EGLDisplay display, int[] major_minor) {
        EglDisplayImpl d = wrap(display);
        if (d == null) return false;
        int[] version = new int[2];
        boolean ok = android.opengl.EGL14.eglInitialize(
                d.handle, version, 0, version, 1);
        if (major_minor != null && major_minor.length >= 2) {
            major_minor[0] = version[0];
            major_minor[1] = version[1];
        }
        return ok;
    }

    @Override
    public boolean eglMakeCurrent(EGLDisplay display, EGLSurface draw, EGLSurface read,
                                  EGLContext context) {
        EglDisplayImpl d = wrap(display);
        if (d == null) return false;
        EglSurfaceImpl dr = wrap(draw);
        EglSurfaceImpl rd = wrap(read);
        EglContextImpl c = wrap(context);
        return android.opengl.EGL14.eglMakeCurrent(d.handle,
                dr != null ? dr.handle : null,
                rd != null ? rd.handle : null,
                c != null ? c.handle : null);
    }

    @Override
    public boolean eglQueryContext(EGLDisplay display, EGLContext context, int attribute,
                                   int[] value) {
        return false;
    }

    @Override
    public String eglQueryString(EGLDisplay display, int name) {
        EglDisplayImpl d = wrap(display);
        if (d == null) return null;
        return android.opengl.EGL14.eglQueryString(d.handle, name);
    }

    @Override
    public boolean eglQuerySurface(EGLDisplay display, EGLSurface surface, int attribute,
                                   int[] value) {
        EglDisplayImpl d = wrap(display);
        EglSurfaceImpl s = wrap(surface);
        if (d == null || s == null || value == null || value.length == 0) return false;
        return android.opengl.EGL14.eglQuerySurface(d.handle, s.handle, attribute, value, 0);
    }

    @Override
    public boolean eglSwapBuffers(EGLDisplay display, EGLSurface surface) {
        EglDisplayImpl d = wrap(display);
        EglSurfaceImpl s = wrap(surface);
        if (d == null || s == null) return false;
        return android.opengl.EGL14.eglSwapBuffers(d.handle, s.handle);
    }

    @Override
    public boolean eglTerminate(EGLDisplay display) {
        EglDisplayImpl d = wrap(display);
        if (d == null) return false;
        return android.opengl.EGL14.eglTerminate(d.handle);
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
