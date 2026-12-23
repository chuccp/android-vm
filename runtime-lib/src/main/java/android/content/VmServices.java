package android.content;

import android.view.WindowManager;
import android.media.AudioManager;

/**
 * VM 宿主平台服务钩子（编译期脚手架）：实现由 libnestvm.so 内建类提供
 * （framework/intrinsics/framework_builtins.cc 注册 intrinsic；builtin_classes.def 排除本类的
 * Java 版本，双实现零容忍——本文件仅让 lib 源码可编译）。
 */
public final class VmServices {
    private VmServices() {
    }

    public static native WindowManager getWindowManager();

    public static native AudioManager getAudioManager();
}
