package android.os;

/**
 * Host-backed Binder for system services that only exist on the host device
 * (for example the Google Play services advertising ID service). The guest
 * framework adapter fills the reply fields from host-provided values; this
 * class implements the wire protocol used by guest AIDL proxies.
 */
public class VmHostBinder extends Binder {
    private String mInterfaceDescriptor = "";
    private String mStringValue = "";
    private int mIntValue = 0;

    public VmHostBinder(String descriptor) {
        mInterfaceDescriptor = descriptor == null ? "" : descriptor;
        attachInterface(null, mInterfaceDescriptor);
    }

    @Override
    protected boolean onTransact(int code, Parcel data, Parcel reply, int flags)
            throws RemoteException {
        if (code == 1) {
            try {
                data.enforceInterface(mInterfaceDescriptor);
            } catch (RuntimeException ignored) {
            }
            reply.writeNoException();
            reply.writeString(mStringValue);
            return true;
        }
        if (code == 2) {
            try {
                data.enforceInterface(mInterfaceDescriptor);
                data.readInt();
            } catch (RuntimeException ignored) {
            }
            reply.writeNoException();
            reply.writeInt(mIntValue);
            return true;
        }
        return super.onTransact(code, data, reply, flags);
    }
}
