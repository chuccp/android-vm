package java.lang;

/**
 * 基元 Class 入口（lib owner）。
 *
 * <p>为什么需要它：javac 会把 {@code int.class} 降级成
 * {@code sget-object Integer.TYPE}。在 {@code Integer} 自己的静态初始化里就变成
 * 自引用——读到的还是零值，于是 TYPE 永远是 null（实证：guest 侧
 * {@code Integer.TYPE} 全程 ref=0x0，反射参数数组出现 null）。
 *
 * <p>这里改由 VM native 面按类型码给出基元 Class，避开自引用。
 */
public final class VmPrimitiveTypes {

    private VmPrimitiveTypes() {
    }

    /**
     * @param code 类型码：'V','Z','B','C','S','I','J','F','D'
     * @return 对应基元类型的 Class 对象
     */
    public static native Class<?> type(char code);
}
