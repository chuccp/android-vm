package android.os;

/** Exception thrown when a Binder transaction fails. */
public class RemoteException extends Exception {
    public RemoteException() {
        super();
    }

    public RemoteException(String message) {
        super(message);
    }
}
