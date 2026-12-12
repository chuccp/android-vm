package java.util;

/**
 * Guest 侧 java.util.ListIterator（lib owner）。
 *
 * <p>按 AOSP/OpenJDK 契约：Iterator 的列表版，支持双向遍历与就地修改。
 * 缺了它，lib 里实现该接口的嵌套迭代器（如 CopyOnWriteArrayList$SnapshotIterator、
 * ArrayList 的迭代器）会在链接期报 interface not found，整类 define/link 失败。
 */
public interface ListIterator<E> extends Iterator<E> {

    boolean hasPrevious();

    E previous();

    int nextIndex();

    int previousIndex();

    @Override
    void remove();

    void set(E e);

    void add(E e);
}
