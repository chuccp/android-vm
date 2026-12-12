package java.util;

/**
 * Guest 侧 java.util.RandomAccess（lib owner）。
 *
 * <p>纯标记接口：AOSP 里它只用于声明“按下标随机访问效率高”，没有任何成员。
 * 缺了它，lib 里 implements RandomAccess 的集合（ArrayList、CopyOnWriteArrayList
 * 等）会在链接期报 "interface not found"，进而让整类 define/link 失败。
 */
public interface RandomAccess {
}
