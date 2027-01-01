package javax.microedition.khronos.egl;

public abstract class EGLContext {
    public EGLContext() {}

    public static EGL getEGL() {
        return VmEgl10.getInstance();
    }

    public abstract javax.microedition.khronos.opengles.GL getGL();
}
