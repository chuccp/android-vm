package android.view;

/** Thrown when a XML layout cannot be inflated. */
public class InflateException extends RuntimeException {
    public InflateException() {
        super();
    }

    public InflateException(String message) {
        super(message);
    }

    public InflateException(String message, Throwable cause) {
        super(message, cause);
    }

    public InflateException(Throwable cause) {
        super(cause);
    }
}
