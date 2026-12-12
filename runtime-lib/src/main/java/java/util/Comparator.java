package java.util;

/** Guest-side java.util.Comparator（lib 纯 Java，零宿主依赖）。 */
public interface Comparator<T> {
    int compare(T o1, T o2);

    boolean equals(Object obj);
}
