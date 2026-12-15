package jdk.internal.util;

import java.util.List;
import java.util.function.BiFunction;

/**
 * Guest JDK bounds-check helpers used by the restored java.util classes.
 *
 * <p>This class is pure Guest Java and is not a VM builtin. It intentionally
 * provides the JDK 17 call shapes (including the message-function overloads)
 * that the restored JDK sources compile against.
 */
public final class Preconditions {
    private Preconditions() {
    }

    public static int checkIndex(int index, int length) {
        return checkIndex(index, length, null);
    }

    public static <X extends RuntimeException> int checkIndex(
            int index, int length,
            BiFunction<String, List<Number>, X> oobMessageFunction) {
        if (index < 0 || index >= length) {
            throw outOfBounds(oobMessageFunction, "Index", index, length);
        }
        return index;
    }

    public static int checkFromToIndex(int fromIndex, int toIndex, int length) {
        return checkFromToIndex(fromIndex, toIndex, length, null);
    }

    public static <X extends RuntimeException> int checkFromToIndex(
            int fromIndex, int toIndex, int length,
            BiFunction<String, List<Number>, X> oobMessageFunction) {
        if (fromIndex < 0 || fromIndex > toIndex || toIndex > length) {
            throw outOfBounds(
                    oobMessageFunction, "Range", fromIndex, toIndex, length);
        }
        return fromIndex;
    }

    public static int checkFromIndexSize(int fromIndex, int size, int length) {
        return checkFromIndexSize(fromIndex, size, length, null);
    }

    public static <X extends RuntimeException> int checkFromIndexSize(
            int fromIndex, int size, int length,
            BiFunction<String, List<Number>, X> oobMessageFunction) {
        if (fromIndex < 0 || size < 0 || size > length - fromIndex) {
            throw outOfBounds(
                    oobMessageFunction, "Range", fromIndex, size, length);
        }
        return fromIndex;
    }

    private static RuntimeException outOfBounds(
            BiFunction<String, List<Number>, ? extends RuntimeException> oobMessageFunction,
            String prefix, int... values) {
        StringBuilder message = new StringBuilder(prefix).append(" ");
        for (int i = 0; i < values.length; i++) {
            if (i > 0) message.append(' ');
            message.append(values[i]);
        }
        if (oobMessageFunction != null) {
            RuntimeException exception = oobMessageFunction.apply("out of bounds", List.of());
            if (exception != null) throw exception;
        }
        return new IndexOutOfBoundsException(message.toString());
    }
}
