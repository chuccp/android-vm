package android.os;

/** Minimal android.os.Debug facade backed by the VM runtime seam. */
public final class Debug {
    private Debug() {
    }

    public static boolean isDebuggerConnected() {
        return VmDebug.isDebuggerConnected();
    }

    public static boolean waitingForDebugger() {
        return VmDebug.waitingForDebugger();
    }
}
