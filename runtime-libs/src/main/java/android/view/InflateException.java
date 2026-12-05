package android.view;

/** Exception raised while constructing a view from an XML resource. */
public class InflateException extends RuntimeException {
    public InflateException() { }
    public InflateException(String detailMessage) { super(detailMessage); }
    public InflateException(String detailMessage, Throwable throwable) {
        super(detailMessage, throwable);
    }
    public InflateException(Throwable throwable) { super(throwable); }
}
