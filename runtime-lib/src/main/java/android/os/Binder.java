package android.os;

import java.io.FileDescriptor;
import java.util.ArrayList;
import java.util.List;

/**
 * In-process Binder implementation used by guest services.
 *
 * <p>Guest services and clients share the same VM process, so transactions
 * dispatch directly to {@link #onTransact(int, Parcel, Parcel, int)}.
 */
public class Binder implements IBinder {
    private final List<DeathRecipient> mDeathRecipients = new ArrayList<DeathRecipient>();
    private IInterface mOwner;
    private String mDescriptor;

    public Binder() {
    }

    public static int getCallingPid() {
        return Process.myPid();
    }

    public static int getCallingUid() {
        return Process.myUid();
    }

    public static int getCallingUidOrThrow() {
        return getCallingUid();
    }

    public static int getCallingWorkSourceUid() {
        return getCallingUid();
    }

    public static long clearCallingIdentity() {
        return (((long) getCallingPid()) << 32) | (getCallingUid() & 0xffffffffL);
    }

    public static void restoreCallingIdentity(long token) {
    }

    public static UserHandle getCallingUserHandle() {
        int uid = getCallingUid();
        return UserHandle.getUserHandleForUid(uid);
    }

    protected boolean onTransact(int code, Parcel data, Parcel reply, int flags)
            throws RemoteException {
        return false;
    }

    public void attachInterface(IInterface owner, String descriptor) {
        mOwner = owner;
        mDescriptor = descriptor;
    }

    @Override
    public String getInterfaceDescriptor() {
        return mDescriptor;
    }

    @Override
    public boolean pingBinder() {
        return true;
    }

    @Override
    public boolean isBinderAlive() {
        return true;
    }

    @Override
    public IInterface queryLocalInterface(String descriptor) {
        if (mDescriptor != null && mDescriptor.equals(descriptor)) {
            return mOwner;
        }
        return null;
    }

    @Override
    public void dump(FileDescriptor fd, String[] args) {
    }

    @Override
    public void dumpAsync(FileDescriptor fd, String[] args) {
    }

    @Override
    public boolean transact(int code, Parcel data, Parcel reply, int flags)
            throws RemoteException {
        return onTransact(code, data, reply, flags);
    }

    @Override
    public void linkToDeath(DeathRecipient recipient, int flags) throws RemoteException {
        if (recipient != null && !mDeathRecipients.contains(recipient)) {
            mDeathRecipients.add(recipient);
        }
    }

    @Override
    public boolean unlinkToDeath(DeathRecipient recipient, int flags) {
        return mDeathRecipients.remove(recipient);
    }

    public final IInterface queryLocalInterfaceOrNull(String descriptor) {
        return queryLocalInterface(descriptor);
    }

    protected int checkCallingPermission(String permission) {
        return 0;
    }

    protected int checkPermission(String permission, int pid, int uid) {
        return 0;
    }
}
