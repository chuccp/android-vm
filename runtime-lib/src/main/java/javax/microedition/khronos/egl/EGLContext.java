package javax.microedition.khronos.egl;

public abstract class EGLContext {
    public EGLContext() {}

    public static EGL getEGL() {
        return null;
    }

    public abstract javax.microedition.khronos.opengles.GL getGL();
}
