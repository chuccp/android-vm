package android.os;

/** Debugger state facade. */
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
