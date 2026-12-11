package java.lang;

/**
 * Thread lifecycle exception required by Thread and ThreadGroup semantics.
 */
public class IllegalThreadStateException extends RuntimeException {
    public IllegalThreadStateException() {
        super();
    }

    public IllegalThreadStateException(String message) {
        super(message);
    }
}
