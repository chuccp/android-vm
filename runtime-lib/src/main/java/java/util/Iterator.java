package java.util;

/** Guest-side iterator interface. */
public interface Iterator<E> {
    boolean hasNext();

    E next();

    default void remove() {
        throw new UnsupportedOperationException();
    }

    default void forEachRemaining(java.util.function.Consumer<? super E> action) {
        java.util.Objects.requireNonNull(action);
        while (hasNext()) {
            action.accept(next());
        }
    }
}
