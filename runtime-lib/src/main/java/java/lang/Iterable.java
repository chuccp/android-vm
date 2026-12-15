package java.lang;

/**
 * Guest-side iterable interface（JDK 在 java.lang，不是 java.util）。
 * for-each 语法依赖这个精确类型，位置错了会直接编译失败。
 */
public interface Iterable<T> {
    java.util.Iterator<T> iterator();

    default void forEach(java.util.function.Consumer<? super T> action) {
        java.util.Objects.requireNonNull(action);
        for (T item : this) {
            action.accept(item);
        }
    }
}
