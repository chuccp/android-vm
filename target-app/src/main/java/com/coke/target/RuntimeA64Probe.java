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
        RuntimeCompletionProbe.gap("a64.jit",
                "Native JIT covers GPR/FP/SIMD data flow, direct control flow, PC-relative access and core state registers; counters, exceptions, fault recovery and complete ISA remain");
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
            Class.forName("com.dexvm.runtime.VmBlockCache")
                    .getMethod("setEnabled", boolean.class)
                    .invoke(null, enabled);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmBlockCache unavailable", error);
        }
    }

    private static int blockCacheEnabled() {
        try {
            return (Boolean) Class.forName("com.dexvm.runtime.VmBlockCache")
                    .getMethod("isEnabled")
                    .invoke(null) ? 1 : 0;
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmBlockCache unavailable", error);
        }
    }

    private static long blockCacheExecutions() {
        try {
            return (Long) Class.forName("com.dexvm.runtime.VmBlockCache")
                    .getMethod("executions")
                    .invoke(null);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmBlockCache unavailable", error);
        }
    }

    private static void setJitEnabled(boolean enabled) {
        try {
            Class.forName("com.dexvm.runtime.VmJit")
                    .getMethod("setEnabled", boolean.class)
                    .invoke(null, enabled);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmJit unavailable", error);
        }
    }

    private static int jitEnabled() {
        try {
            return (Boolean) Class.forName("com.dexvm.runtime.VmJit")
                    .getMethod("isEnabled")
                    .invoke(null) ? 1 : 0;
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmJit unavailable", error);
        }
    }

    private static long jitExecutions() {
        try {
            return (Long) Class.forName("com.dexvm.runtime.VmJit")
                    .getMethod("executions")
                    .invoke(null);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmJit unavailable", error);
        }
    }

    private static long jitInstructions() {
        try {
            return (Long) Class.forName("com.dexvm.runtime.VmJit")
                    .getMethod("instructions")
                    .invoke(null);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("VmJit unavailable", error);
        }
    }
}
