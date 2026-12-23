package com.nestvm.host.scene.model;

/** One typed property entry of a SceneNode. */
public final class SceneTypedProperty {
    public final int key;
    public final int type;
    public final byte[] payload;

    public SceneTypedProperty(int key, int type, byte[] payload) {
        this.key = key;
        this.type = type;
        this.payload = payload == null ? new byte[0] : payload;
    }

    public String stringValue() {
        try {
            return new String(payload, java.nio.charset.StandardCharsets.UTF_8);
        } catch (Throwable ignored) {
            return "";
        }
    }

    public int uint32Value() {
        if (payload.length < 4) return 0;
        return (payload[0] & 0xFF)
                | ((payload[1] & 0xFF) << 8)
                | ((payload[2] & 0xFF) << 16)
                | ((payload[3] & 0xFF) << 24);
    }
}
