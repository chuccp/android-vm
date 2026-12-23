package com.coke.target;

import com.coke.vm.HardenedNativeFixture;

final class RuntimeA64Probe {
    private RuntimeA64Probe() {}

    static void run() {
        RuntimeCompletionProbe.check("a64.fp", () ->
                RuntimeCompletionProbe.expect(RuntimeA64ProbeNative.nativeFpProbe(), 701));
        RuntimeCompletionProbe.check("a64.atomic", () ->
                RuntimeCompletionProbe.expect(RuntimeA64ProbeNative.nativeAtomicProbe(), 702));
        RuntimeCompletionProbe.check("a64.simd", () ->
                RuntimeCompletionProbe.expect(RuntimeA64ProbeNative.nativeSimdProbe(), 703));
        RuntimeCompletionProbe.check("a64.crypto", () ->
                RuntimeCompletionProbe.expect(
                        RuntimeA64ProbeNative.nativeCryptoProbe(), 716));
        RuntimeCompletionProbe.check("a64.jnigraphics", () -> {
            android.graphics.Bitmap bitmap = android.graphics.Bitmap.createBitmap(
                    2, 2, android.graphics.Bitmap.Config.ARGB_8888);
            RuntimeCompletionProbe.expect(
                    RuntimeA64ProbeNative.nativeJniGraphicsProbe(bitmap), 717);
            RuntimeCompletionProbe.expect(bitmap.getPixel(0, 0), 0xFF102030);
            RuntimeCompletionProbe.expect(bitmap.getPixel(1, 1), 0xFFA0B0C0);
            setJitEnabled(true);
            try {
                android.graphics.Bitmap jitBitmap =
                        android.graphics.Bitmap.createBitmap(
                                2, 2,
                                android.graphics.Bitmap.Config.ARGB_8888);
                RuntimeCompletionProbe.expect(
                        RuntimeA64ProbeNative.nativeJniGraphicsProbe(jitBitmap),
                        717);
                RuntimeCompletionProbe.expect(jitBitmap.getPixel(0, 0),
                        0xFF102030);
                RuntimeCompletionProbe.expect(jitBitmap.getPixel(1, 1),
                        0xFFA0B0C0);
            } finally {
                setJitEnabled(false);
            }
        });
        RuntimeCompletionProbe.check("a64.pthread", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probePthread(), 588));
        RuntimeCompletionProbe.check("a64.math", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeMath(), 597));
        RuntimeCompletionProbe.check("a64.format", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeFormat(), 596));
        RuntimeCompletionProbe.check("a64.libc", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeLibc(), 599));
        RuntimeCompletionProbe.check("a64.system", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeSystem(), 598));
        RuntimeCompletionProbe.check("a64.environment", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeEnv(), 601));
        RuntimeCompletionProbe.check("jni.thread_attach", () ->
                RuntimeCompletionProbe.expect(
                        RuntimeA64ProbeNative.nativeJniAttachProbe(), 704));
        RuntimeCompletionProbe.check("jni.checkjni", () ->
                RuntimeCompletionProbe.expect(
                        RuntimeA64ProbeNative.nativeCheckJniProbe(), 705));
        RuntimeCompletionProbe.check("a64.block_cache", () -> {
            setBlockCacheEnabled(false);
            RuntimeCompletionProbe.expect(blockCacheEnabled(), 0);
            RuntimeCompletionProbe.expect(HardenedNativeFixture.probeBlockCache(), 708);
            long before = blockCacheExecutions();
            setBlockCacheEnabled(true);
            RuntimeCompletionProbe.expect(blockCacheEnabled(), 1);
            RuntimeCompletionProbe.expect(HardenedNativeFixture.probeBlockCache(), 708);
            if (blockCacheExecutions() <= before) {
                throw new AssertionError("decoded block cache was not executed");
            }
            setBlockCacheEnabled(false);
        });
        RuntimeCompletionProbe.check("a64.native_jit", () -> {
            setJitEnabled(false);
            try {
                RuntimeCompletionProbe.expect(jitEnabled(), 0);
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeNativeJit(), 708);
                long before = jitExecutions();
                setJitEnabled(true);
                RuntimeCompletionProbe.expect(jitEnabled(), 1);
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeNativeJit(), 708);
                RuntimeCompletionProbe.expect(
                        RuntimeA64ProbeNative.nativeMemoryProbe(), 709);
                RuntimeCompletionProbe.expect(
                        RuntimeA64ProbeNative.nativeFpProbe(), 701);
                RuntimeCompletionProbe.expect(
                        RuntimeA64ProbeNative.nativeSimdProbe(), 703);
                if (jitExecutions() <= before) {
                    throw new AssertionError("native JIT block was not executed");
                }
                if (jitFallbacks() < 0 || jitBoundaries() < 0 ||
                        jitBlocks() < 0 ||
                        jitLastUnsupportedPc() < 0) {
                    throw new AssertionError("native JIT diagnostics unavailable");
                }
                jitLastUnsupportedInstruction();
            } finally {
                setJitEnabled(false);
            }
        });
        checkJitFixture("a64.native_jit_control_flow", 711,
                HardenedNativeFixture::probeNativeJitControlFlow);
        checkJitFixture("a64.native_jit_bit_branch", 712,
                HardenedNativeFixture::probeNativeJitBitBranch);
        checkJitFixture("a64.native_jit_call", 713,
                HardenedNativeFixture::probeNativeJitCall);
        checkJitFixture("a64.native_jit_system", 714,
                RuntimeA64ProbeNative::nativeSystemProbe);
        checkJitFixture("a64.native_jit_fault", 715,
                RuntimeA64ProbeNative::nativeFaultProbe);
        checkJitFixture("a64.native_jit_syscall", 589,
                HardenedNativeFixture::probeSyscall);
        checkJitFixture("a64.native_jit_signal", 595,
                HardenedNativeFixture::probeSignal);
        checkJitFixture("a64.native_jit_system_libs", 598,
                HardenedNativeFixture::probeSystem);
        checkJitFixture("a64.native_jit_atomic", 702,
                RuntimeA64ProbeNative::nativeAtomicProbe);
        checkJitFixture("a64.native_jit_crypto", 716,
                RuntimeA64ProbeNative::nativeCryptoProbe);
        checkJitFixture("a64.native_jit_smc", 593,
                HardenedNativeFixture::probeSmc);
        RuntimeCompletionProbe.gap("a64.jit",
                "Native JIT covers GPR, extended integer NEON (table/permute/narrow/compare/reduction families), SIMD&FP loads/stores including LD1/LD2 structures, scalar FP (except FP-to-GPR conversions) and selected vector FP with trap fallback, control flow, PC-relative access, state registers, fault recovery, runtime boundaries, and AES/PMULL/SHA-1/2/512/SHA-3 when the host exposes those features; instructions that actually use Guest x28 as a GPR (reserved for the JIT frame), FP-to-GPR conversions, some system/vector-FP decoder families, complete exception frames and intentional atomic/exclusive runtime boundaries remain");
    }

    private static void checkJitFixture(
            String id, int expected, java.util.function.IntSupplier fixture) {
        RuntimeCompletionProbe.check(id, () -> {
            setJitEnabled(false);
            try {
                RuntimeCompletionProbe.expect(fixture.getAsInt(), expected);
                long beforeExecutions = jitExecutions();
                long beforeInstructions = jitInstructions();
                setJitEnabled(true);
                RuntimeCompletionProbe.expect(fixture.getAsInt(), expected);
                if (jitExecutions() <= beforeExecutions) {
                    throw new AssertionError("native JIT block was not executed");
                }
                if (jitInstructions() <= beforeInstructions) {
                    throw new AssertionError(
                            "native JIT instruction count did not grow");
                }
            } finally {
                setJitEnabled(false);
            }
        });
    }

    private static void setBlockCacheEnabled(boolean enabled) {
        try {
            Class.forName("com.nestvm.runtime.VmBlockCache")
                    .getMethod("setEnabled", boolean.class)
                    .invoke(null, enabled);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmBlockCache unavailable", error);
        }
    }

    private static int blockCacheEnabled() {
        try {
            return (Boolean) Class.forName("com.nestvm.runtime.VmBlockCache")
                    .getMethod("isEnabled")
                    .invoke(null) ? 1 : 0;
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmBlockCache unavailable", error);
        }
    }

    private static long blockCacheExecutions() {
        try {
            return (Long) Class.forName("com.nestvm.runtime.VmBlockCache")
                    .getMethod("executions")
                    .invoke(null);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmBlockCache unavailable", error);
        }
    }

    private static void setJitEnabled(boolean enabled) {
        try {
            Class.forName("com.nestvm.runtime.VmJit")
                    .getMethod("setEnabled", boolean.class)
                    .invoke(null, enabled);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmJit unavailable", error);
        }
    }

    private static int jitEnabled() {
        try {
            return (Boolean) Class.forName("com.nestvm.runtime.VmJit")
                    .getMethod("isEnabled")
                    .invoke(null) ? 1 : 0;
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmJit unavailable", error);
        }
    }

    private static long jitExecutions() {
        try {
            return (Long) Class.forName("com.nestvm.runtime.VmJit")
                    .getMethod("executions")
                    .invoke(null);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmJit unavailable", error);
        }
    }

    private static long jitInstructions() {
        try {
            return (Long) Class.forName("com.nestvm.runtime.VmJit")
                    .getMethod("instructions")
                    .invoke(null);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmJit unavailable", error);
        }
    }

    private static long jitFallbacks() {
        return invokeJitLong("fallbacks");
    }

    private static long jitBoundaries() {
        return invokeJitLong("boundaries");
    }

    private static long jitBlocks() {
        return invokeJitLong("blocks");
    }

    private static long jitLastUnsupportedPc() {
        return invokeJitLong("lastUnsupportedPc");
    }

    private static int jitLastUnsupportedInstruction() {
        try {
            return (Integer) Class.forName("com.nestvm.runtime.VmJit")
                    .getMethod("lastUnsupportedInstruction")
                    .invoke(null);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmJit unavailable", error);
        }
    }

    private static long invokeJitLong(String method) {
        try {
            return (Long) Class.forName("com.nestvm.runtime.VmJit")
                    .getMethod(method)
                    .invoke(null);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmJit unavailable", error);
        }
    }
}
