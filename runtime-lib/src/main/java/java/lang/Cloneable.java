package java.lang;

/**
 * Guest 侧 java.lang.Cloneable（lib owner）。
 *
 * <p>纯标记接口，AOSP 里没有任何成员：实现它的类表示允许 Object.clone() 逐位复制。
 * 缺了它，lib 里 implements Cloneable 的类（如 ArrayList、CopyOnWriteArrayList）
 * 会在链接期报 "interface not found"，整类 define/link 失败。
 */
public interface Cloneable {
}
