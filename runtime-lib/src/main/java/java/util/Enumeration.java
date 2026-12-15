package java.util;

/** Minimal JDK Enumeration used by legacy libraries such as androidx.multidex. */
public interface Enumeration<E> {
    boolean hasMoreElements();

    E nextElement();
}
