package com.coke.target;

final class RuntimeLargeAppProbe {
    private RuntimeLargeAppProbe() {}

    static void run() {
        RuntimeCompletionProbe.check("largeapp.coroutines", () -> {
            RuntimeThirdPartyCoroutineFixture fixture =
                    new RuntimeThirdPartyCoroutineFixture();
            RuntimeCompletionProbe.expect(fixture.structuredConcurrencyFlow(), 301);
            RuntimeCompletionProbe.expect(fixture.channelFlow(), 302);
            RuntimeCompletionProbe.expect(fixture.flowPipelineFlow(), 303);
        });
        RuntimeCompletionProbe.check("largeapp.json", () -> {
            RuntimeThirdPartyCoroutineFixture fixture =
                    new RuntimeThirdPartyCoroutineFixture();
            RuntimeCompletionProbe.expect(fixture.thirdPartyLibrariesFlow(), 401);
            RuntimeCompletionProbe.expect(fixture.fastJsonFlow(), 403);
            RuntimeCompletionProbe.expect(fixture.fastJson2Flow(), 404);
        });
        RuntimeCompletionProbe.check("largeapp.netty", () -> {
            RuntimeThirdPartyCoroutineFixture fixture =
                    new RuntimeThirdPartyCoroutineFixture();
            RuntimeCompletionProbe.expect(fixture.nettyByteBufFlow(), 405);
            RuntimeCompletionProbe.expect(fixture.nettyEmbeddedChannelFlow(), 407);
        });
        RuntimeCompletionProbe.check("largeapp.rxjava", () -> {
            RuntimeThirdPartyCoroutineFixture fixture =
                    new RuntimeThirdPartyCoroutineFixture();
            RuntimeCompletionProbe.expect(fixture.rxJavaObservableFlow(), 411);
            RuntimeCompletionProbe.expect(fixture.rxJavaErrorAndCancellationFlow(), 413);
        });
    }
}
