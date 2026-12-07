package com.coke.target;

import com.coke.vm.HardenedNativeFixture;

final class RuntimeElfProbe {
    private RuntimeElfProbe() {}

    static void run() {
        RuntimeCompletionProbe.check("elf.needed", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeAdvanced(), 590));
        RuntimeCompletionProbe.check("elf.android_packed_rela", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeAndroidPacked(), 591));
        RuntimeCompletionProbe.check("elf.syscall_dlopen", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeSyscall(), 589));
        RuntimeCompletionProbe.check("elf.transitive_needed", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeNeededGraph(), 706));
        RuntimeCompletionProbe.check("elf.libcxx_shared", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeSharedCxx(), 707));
    }
}
