package android.content;

/**
 * VM 进程身份钩子（编译期脚手架）：实现由 libnestvm.so 内建类提供
 * （framework/intrinsics/framework_builtins.cc 注册 intrinsic；builtin_classes.def 排除本类的
 * Java 版本，双实现零容忍——本文件仅让 lib 源码可编译）。
 */
public final class VmIdentity {
    private VmIdentity() {
    }

    public static native String packageName();

    /** 按当前 manifest 投影指定组件的 ActivityInfo；查无时由 native 侧抛 NameNotFoundException。 */
    public static native android.content.pm.ActivityInfo getActivityInfo(
            android.content.ComponentName component, int flags);
}
