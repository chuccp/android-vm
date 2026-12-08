package android.os;

/** Native debugger state seam. */
public final class VmDebug {
    private VmDebug() {
    }

    public static native boolean isDebuggerConnected();
    public static native boolean waitingForDebugger();
}
