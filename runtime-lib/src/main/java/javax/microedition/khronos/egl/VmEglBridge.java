package javax.microedition.khronos.egl;

/**
 * EGL10 到 VM GL10 实现的桥接入口。
 *
 * <p>编译期占位：运行时由内核内建类同名实现接管（见 framework_vmgl10.cc），
 * 返回落到真实 GLES1 驱动的 GL10 实例。
 */
public final class VmEglBridge {
    private VmEglBridge() {}
    public static javax.microedition.khronos.opengles.GL createGL() {
        return null;
    }
}
