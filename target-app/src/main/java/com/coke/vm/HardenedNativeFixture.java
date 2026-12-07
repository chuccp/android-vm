package com.coke.vm;

/**
 * R8 加固 .so JNI 绑定面（target-app 考卷收官轮）。
 *
 * 绑定 target-app 的 libhardened_fixture.so（预期值见 v1 GuestNativeLibraryTest.kt
 * / tests/jni_shell 壳形态同源手法）：静态导出 a/b/c + register() 走
 * RegisterNatives 注册 a-g 共 7 个方法，并导出 pthread/syscall 探测符号。加载走真实 app 路径：
 * {@link HardenedNativeLoader} 的 static 块 System.loadLibrary（payload 先于
 * fixture，同 jni_shell 先例；fixture DT_NEEDED 直链 payload）。
 *
 * probe* 方法 = 哨兵契约（全对返回 581..587，失败返回缺口码）；JNI 语义
 * 判据按 Android/JNI 文档，非 fixture 特判。
 */
public final class HardenedNativeFixture {
    private static volatile int callbackValue;
    // a/b/c 计数镜像（probe 面自洽：c() 键 = count ^ (pid ^ tracer)）
    private static volatile int nativeCalls;

    private HardenedNativeFixture() {
    }

    /** JNI 入口表绑定（Java_* 导出符号解析；register 内 RegisterNatives）。 */
    public static native void register();

    /** cookie 校验 + 跨库混合运算。 */
    public static native int a(int value);

    /** Rolling-XOR 解密文本（NewStringUTF 语义面）。 */
    public static native String b();

    /** dladdr 自省 + getpid 键（跨库活性）。 */
    public static native int c();

    /** byte[] Rolling-XOR 变换 + 空指针 ThrowNew（Get/SetByteArrayRegion 面）。 */
    public static native byte[] d(byte[] input);

    /** ThrowNew(IllegalArgumentException, "hardened-native-failure")。 */
    public static native void e();

    /** 跨库完整性（cookie + hp_alive_7f + dladdr）。 */
    public static native int f();

    /** JNI 上调 Java 静态回调（0x4f21）。 */
    public static native int g();

    /** 完整 pthread 属性、身份、mutex/spin 与 FUTEX_WAKE_OP 路径。 */
    public static native int nativePthreadProbe();

    /** Guest syscall、FD、mmap 与 Guest dlopen/dlsym 探针。 */
    public static native int nativeSyscallProbe();

    /** Entry module resolves its sole DT_NEEDED dependency. */
    public static native int nativeNeededProbe();

    /** Runtime uses packaged libc++_shared for STL, locale and exceptions. */
    public static native int nativeCxxSharedProbe();

    /** Integer decoded-block cache equivalence probe. */
    public static native int nativeBlockCacheProbe();

    /** Native JIT conditional branch and flag-loop probe. */
    public static native int nativeControlFlowProbe();

    /** Native JIT CBZ/CBNZ/TBZ/TBNZ probe. */
    public static native int nativeBitBranchProbe();

    /** Native JIT BL and RET-register probe. */
    public static native int nativeCallProbe();

    /** Packed RELR + IFUNC target module probe. */
    public static native int nativeAdvancedProbe();

    /** Legacy Android packed RELA probe. */
    public static native int nativeAndroidPackedProbe();

    /** PT_TLS and per-thread ELF TLS probe. */
    public static native int nativeTlsProbe();

    /** Guest self-modifying code and code-epoch invalidation probe. */
    public static native int nativeSmcProbe();

    /** JNI method, primitive-array and string dispatch probe. */
    public static native int nativeJniBehaviorProbe();

    /** Guest signal handler, mask and ucontext probe. */
    public static native int nativeSignalProbe();

    /** Guest snprintf/vasprintf and Android log formatting probe. */
    public static native int nativeFormatProbe();

    /** Guest libm single/double precision probe. */
    public static native int nativeMathProbe();

    /** Guest uname/time/prctl/ptrace observation probe. */
    public static native int nativeSystemProbe();

    /** Guest string, ctype and numeric conversion probe. */
    public static native int nativeLibcProbe();

    /** Guest socketpair/read/write/shutdown probe. */
    public static native int nativeSocketProbe();

    /** Guest private environment table probe. */
    public static native int nativeEnvProbe();

    /** JNI direct-buffer address/capacity and Java read/write round-trip. */
    public static native int nativeDirectBufferProbe();

    public static int callbackValue() {
        return callbackValue;
    }

    public static void onNativeCallback(int value) {
        callbackValue = value;
    }

    public static int jniBehaviorValue() {
        return 594;
    }

    // ---- 哨兵探针（R8 断言面；581..587=通过）----

    /** a(7) == (7^0x5a5a)*31+4919 + hp_mix_7f(7) = 722178 -> 581。 */
    public static int probeMixed() {
        HardenedNativeLoader.ensureLoaded();
        int expected = ((7 ^ 0x5a5a) * 31 + 4919) + (((7 * 17) ^ 0x33) + 0x44);
        nativeCalls++;
        return a(7) == expected && nativeDirectBufferProbe() == 603 ? 581 : 0;
    }

    /** b() == "vm-hardened-so" -> 582。 */
    public static int probeDecrypted() {
        HardenedNativeLoader.ensureLoaded();
        nativeCalls++;
        return "vm-hardened-so".equals(b()) ? 582 : 0;
    }

    /** c() 有效（非 -1/-2）且计数键一致（c() == count ^ getpid()^(TracerPid?1:0)）-> 583。 */
    public static int probeSelfIntegrity() {
        HardenedNativeLoader.ensureLoaded();
        // g_fixture_calls 仅 a/b 自增（c/d/e/f/g 不自增）；nativeCalls 为镜像。
        // c() 键 = g_fixture_calls ^ RuntimeKey，RuntimeKey = pid ^ (tracer?1:0)。
        int base = nativeCalls;
        int first = c();
        int second = c();
        if (first < 0 || second < 0) {
            return -1;
        }
        if (first != second) {
            return -2;  // c() 不自增：连续两次读数必须一致
        }
        int pid = android.os.Process.myPid();
        return (first == (base ^ pid) || first == (base ^ (pid ^ 1))) ? 583 : -3;
    }

    /** d() 滚动 XOR 数组拷贝往返 + null -> NullPointerException -> 584。 */
    public static int probeArray() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        byte[] source = new byte[] {1, 2, 3, 4, 5};
        byte[] expected = new byte[source.length];
        byte rolling = 0x5d;
        for (int index = 0; index < source.length; index++) {
            expected[index] = (byte) (source[index] ^ rolling);
            rolling = (byte) (rolling * 33 + 0x17 + index);
        }
        byte[] got = d(source);
        if (got == null || got.length != expected.length) {
            return -1;
        }
        for (int index = 0; index < expected.length; index++) {
            if (got[index] != expected[index]) {
                return -2;
            }
        }
        try {
            d(null);
            return -3;
        } catch (NullPointerException expectedException) {
            return "hardened byte array is null".equals(expectedException.getMessage()) ? 584 : -4;
        }
    }

    /** e() ThrowNew(IllegalArgumentException, "hardened-native-failure") -> 585。 */
    public static int probeThrow() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        try {
            e();
            return -1;
        } catch (IllegalArgumentException expectedException) {
            return "hardened-native-failure".equals(expectedException.getMessage()) ? 585 : -2;
        }
    }

    /** f() == hp_mix_7f(11) = 204（跨库完整性）-> 586。 */
    public static int probeIntegrity() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        return f() == (((11 * 17) ^ 0x33) + 0x44) ? 586 : 0;
    }

    /** g() == 0x4f21 且回调观察值一致 -> 587。 */
    public static int probeCallback() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        int got = g();
        return got == 0x4f21 && callbackValue == 0x4f21 ? 587 : 0;
    }

    /** pthread attrs/tid/name/mutex/spin/syscall(FUTEX_WAKE_OP) 全通过 -> 588。 */
    public static int probePthread() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        int result = nativePthreadProbe();
        return result == 588 ? 588 : result;
    }

    /** syscall/FD/mmap/dlopen 全通过 -> 589。 */
    public static int probeSyscall() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        int result = nativeSyscallProbe();
        return result == 589 ? 589 : result;
    }

    /** Entry library loads an un-preloaded DT_NEEDED leaf module. */
    public static int probeNeededGraph() {
        HardenedNativeLoader.loadNeededGraph();
        int result = nativeNeededProbe();
        return result == 706 ? 706 : result;
    }

    /** Exercises C++ runtime services from a c++_shared-linked module. */
    public static int probeSharedCxx() {
        HardenedNativeLoader.loadSharedCxx();
        int result = nativeCxxSharedProbe();
        return result == 707 ? 707 : result;
    }

    /** Load and call the decoded-block cache equivalence fixture. */
    public static int probeBlockCache() {
        HardenedNativeLoader.loadBlockCache();
        int result = nativeBlockCacheProbe();
        return result == 708 ? 708 : result;
    }

    /** Use the same fixture to verify native JIT execution. */
    public static int probeNativeJit() {
        HardenedNativeLoader.loadBlockCache();
        int result = nativeBlockCacheProbe();
        return result == 708 ? 708 : result;
    }

    public static int probeNativeJitControlFlow() {
        HardenedNativeLoader.loadBlockCache();
        int result = nativeControlFlowProbe();
        return result == 711 ? 711 : result;
    }

    public static int probeNativeJitBitBranch() {
        HardenedNativeLoader.loadBlockCache();
        int result = nativeBitBranchProbe();
        return result == 712 ? 712 : result;
    }

    public static int probeNativeJitCall() {
        HardenedNativeLoader.loadBlockCache();
        int result = nativeCallProbe();
        return result == 713 ? 713 : result;
    }

    /** packed RELR + IFUNC resolver 全通过 -> 590。 */
    public static int probeAdvanced() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAdvanced();
        int result = nativeAdvancedProbe();
        return result == 590 ? 590 : result;
    }

    /** Android packed RELA 全通过 -> 591。 */
    public static int probeAndroidPacked() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndroidPacked();
        int result = nativeAndroidPackedProbe();
        return result == 591 ? 591 : result;
    }

    /** PT_TLS initial-exec + GuestThread TLS isolation -> 592。 */
    public static int probeTls() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadTls();
        int result = nativeTlsProbe();
        return result == 592 ? 592 : result;
    }

    /** Guest instruction overwrite + __clear_cache -> 593。 */
    public static int probeSmc() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadSmc();
        int result = nativeSmcProbe();
        return result == 593 ? 593 : result;
    }

    /** JNI method/array/string behavior -> 594。 */
    public static int probeJniBehavior() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        int result = nativeJniBehaviorProbe();
        return result == 594 ? 594 : result;
    }

    /** Guest raise/sigaction/ucontext round-trip -> 595。 */
    public static int probeSignal() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadSignal();
        int result = nativeSignalProbe();
        return result == 595 ? 595 : result;
    }

    /** Guest printf family and varargs -> 596. */
    public static int probeFormat() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        int result = nativeFormatProbe();
        return result == 596 ? 596 : result;
    }

    /** Guest libm symbols and FP return ABI -> 597. */
    public static int probeMath() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        int result = nativeMathProbe();
        return result == 597 ? 597 : result;
    }

    /** Guest hardening observation surface -> 598. */
    public static int probeSystem() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        int result = nativeSystemProbe();
        return result == 598 ? 598 : result;
    }

    /** Guest libc string/ctype conversion -> 599. */
    public static int probeLibc() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        int result = nativeLibcProbe();
        return result == 599 ? 599 : result;
    }

    /** Guest native socket path -> 600. */
    public static int probeSocket() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        int result = nativeSocketProbe();
        return result == 600 ? 600 : result;
    }

    /** Guest environment isolation -> 601. */
    public static int probeEnv() {
        HardenedNativeLoader.ensureLoaded();
        HardenedNativeLoader.loadAndRegister();
        int result = nativeEnvProbe();
        return result == 601 ? 601 : result;
    }
}
