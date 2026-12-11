package java.lang;

/**
 * Minimal Guest-side task interface required by Thread and VM host facades.
 *
 * <p>Execution remains owned by the Guest runtime; this interface carries no
 * host state and does not duplicate a JDK implementation.
 */
@FunctionalInterface
public interface Runnable {
    void run();
}
