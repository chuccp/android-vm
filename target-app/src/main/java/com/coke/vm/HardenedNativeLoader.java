package com.coke.vm;

/**
 * R8 加固 .so 加载 fixture（真实 app 路径）：static 块 System.loadLibrary——
 * payload 先于 fixture（jni_shell 先例；fixture DT_NEEDED 直链 payload，链接器
 * 带依赖解析）。加载链路：guest System.loadLibrary -> VM LoadLibraryCommon ->
 * 设备 LibraryLoader -> 按设备 ABI 从 APK 提取 -> 架构对应 native backend 执行
 * JNI_OnLoad
 * （构造 cookie/TracerPid 路径/dladdr/版本协商 JNI_VERSION_1_6）。
 * ensureLoaded() 仅触发类初始化（加载失败 = ExceptionInInitializerError 上抛）。
 */
public final class HardenedNativeLoader {
    static {
        System.loadLibrary("hardened_payload");
        System.loadLibrary("hardened_fixture");
    }

    private HardenedNativeLoader() {
    }

    /** 触发 <clinit>（加载 .so）；幂等。 */
    public static void ensureLoaded() {
    }

    /** 加载 + RegisterNatives 入口表绑定（Java_com_coke_vm_..._register）。 */
    public static int loadAndRegister() {
        HardenedNativeFixture.register();
        return 580;
    }

    /** Load the packed-RELR + IFUNC compatibility module. */
    public static int loadAdvanced() {
        System.loadLibrary("hardened_ifunc_provider");
        System.loadLibrary("hardened_advanced");
        return 590;
    }

    /** Load the legacy Android packed RELA compatibility module. */
    public static int loadAndroidPacked() {
        System.loadLibrary("hardened_android_packed");
        return 591;
    }

    /** Load an entry module whose leaf dependency is not preloaded. */
    public static int loadNeededGraph() {
        System.loadLibrary("hardened_dependency_entry");
        return 706;
    }

    /** Load the module linked against the packaged libc++_shared runtime. */
    public static int loadSharedCxx() {
        System.loadLibrary("hardened_cxx_shared");
        return 707;
    }

    /** Load the integer decoded-block cache equivalence fixture. */
    public static int loadBlockCache() {
        System.loadLibrary("hardened_block_cache");
        return 708;
    }

    /** Load the PT_TLS / per-thread ELF TLS compatibility module. */
    public static int loadTls() {
        System.loadLibrary("hardened_tls");
        return 592;
    }

    /** Load the self-modifying-code compatibility module. */
    public static int loadSmc() {
        System.loadLibrary("hardened_smc");
        return 593;
    }

    /** Load the Guest signal compatibility module. */
    public static int loadSignal() {
        System.loadLibrary("hardened_signal");
        return 595;
    }
}
