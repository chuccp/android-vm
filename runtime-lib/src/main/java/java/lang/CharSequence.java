package java.lang;

/**
 * Guest 侧 java.lang.CharSequence（lib owner）。
 *
 * <p>lib 缺这个接口时，任何以 CharSequence 为参数的类型解析都会
 * NoClassDefFoundError——实证：{@code Paint.measureText(CharSequence,int,int)}
 * 在 TextView.onMeasure 里炸掉，measure 中断后整棵场景树 bounds 归零、界面空白。
 *
 * <p>实现方：内建 String/StringBuilder 由 class_linker 的
 * pending_builtin_ifaces 在接口定义后补挂（builtins.cc 已登记）。
 */
public interface CharSequence {

    int length();

    char charAt(int index);

    CharSequence subSequence(int start, int end);

    String toString();
}
