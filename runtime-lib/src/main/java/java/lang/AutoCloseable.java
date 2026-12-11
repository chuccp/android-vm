package java.lang;

/**
 * Guest-side closure contract required by VM-owned primitive facades.
 *
 * <p>Lifecycle behavior is implemented by each facade over its native handle;
 * this interface only supplies the Java compile-time contract.
 */
public interface AutoCloseable {
    void close() throws Exception;
}
