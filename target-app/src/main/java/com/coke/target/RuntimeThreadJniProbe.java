package com.coke.target;

import com.coke.vm.HardenedNativeFixture;

final class RuntimeThreadJniProbe {
    private RuntimeThreadJniProbe() {}

    static void run() {
        RuntimeCompletionProbe.check("native.tls", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeTls(), 592));
        RuntimeCompletionProbe.check("native.signal", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeSignal(), 595));
        RuntimeCompletionProbe.check("native.jni", () ->
                RuntimeCompletionProbe.expect(HardenedNativeFixture.probeJniBehavior(), 594));
    }
}
