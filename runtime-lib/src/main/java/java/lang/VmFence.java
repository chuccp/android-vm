package java.lang;

/**
 * Guest Java facade for VM-owned memory fences.
 */
public final class VmFence {
    private VmFence() {
    }

    public static native void acquire();
    public static native void release();
    public static native void acqRel();
    public static native void seqCst();
    public static native void signal();
}
