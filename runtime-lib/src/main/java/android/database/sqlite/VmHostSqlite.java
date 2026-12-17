package android.database.sqlite;

/**
 * Narrow host seam for Android SQLiteDatabase semantics.
 * All methods are implemented by the VM as intrinsics and dispatch to the
 * host SqliteBridge; payloads are opaque little-endian byte arrays.
 */
public final class VmHostSqlite {
    private VmHostSqlite() {
    }

    public static native boolean available();

    public static native byte[] open(String guestPath, int flags, int busyTimeoutMs,
                                     boolean wal);

    public static native byte[] request(int op, long dbId, byte[] payload);

    public static native byte[] deleteDatabase(String guestPath);
}