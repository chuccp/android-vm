package android.os;

/** Runtime seam for debugger state (bound to VM intrinsics). */
public final class VmDebug {
    private VmDebug() {
    }

    public static native boolean isDebuggerConnected();

    public static native boolean waitingForDebugger();
}
