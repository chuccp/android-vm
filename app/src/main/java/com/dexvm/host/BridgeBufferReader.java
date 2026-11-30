package com.dexvm.host;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;

final class BridgeBufferReader {
    private BridgeBufferReader() {
    }

    static String readUtf8(ByteBuffer buffer) {
        if (buffer.remaining() < 4) return "";
        int length = buffer.getInt();
        if (length <= 0 || length > buffer.remaining()) return "";
        byte[] bytes = new byte[length];
        buffer.get(bytes);
        return new String(bytes, StandardCharsets.UTF_8);
    }
}
