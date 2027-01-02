package android.net;

/** android.net.Credentials（AF_UNIX SO_PEERCRED 语义）。 */
public class Credentials {
    private final int mPid;
    private final int mUid;
    private final int mGid;

    public Credentials(int pid, int uid, int gid) {
        this.mPid = pid;
        this.mUid = uid;
        this.mGid = gid;
    }

    public int getPid() {
        return mPid;
    }

    public int getUid() {
        return mUid;
    }

    public int getGid() {
        return mGid;
    }
}
