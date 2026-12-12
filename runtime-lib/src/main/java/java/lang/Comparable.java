package java.lang;

/**
 * Guest-side ordering interface (JDK 面，零宿主依赖)。
 *
 * <p>它是 {@code java.io.File} 等 lib 类的 implements 目标：此前缺失时这些类会
 * 定义失败（interface not found），只能靠宿主类回落兜住。
 */
public interface Comparable<T> {
    int compareTo(T o);
}
