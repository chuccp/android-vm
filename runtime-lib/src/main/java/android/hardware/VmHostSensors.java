package android.hardware;

/** Narrow host seam for sensor discovery and event delivery. */
public final class VmHostSensors {
    private VmHostSensors() {
    }

    public static native String list();

    public static native int pollEvent(float[] values, long[] timestamp);
}
