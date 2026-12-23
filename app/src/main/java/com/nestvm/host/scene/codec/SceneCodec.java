package com.nestvm.host.scene.codec;

import com.nestvm.host.scene.model.SceneFrame;
import com.nestvm.host.scene.model.ScenePatch;
import com.nestvm.host.scene.model.SceneSemantics;

/** SCN1 v12 entry point for the host. Any decode failure returns null. */
public final class SceneCodec {
    public static final int MAGIC = 0x314E4353; // "SCN1", little endian
    public static final int VERSION = SceneSemantics.VERSION;
    public static final int KIND_FULL = 1;
    public static final int KIND_PATCH = 2;

    public static SceneFrame decodeFrame(byte[] envelope) {
        try {
            return new SceneReader().readFrame(envelope);
        } catch (Throwable error) {
            lastError = error.getMessage() == null
                    ? error.getClass().getSimpleName() : error.getMessage();
            return null;
        }
    }

    public static ScenePatch decodePatch(byte[] envelope) {
        try {
            return new SceneReader().readPatch(envelope);
        } catch (Throwable error) {
            lastError = error.getMessage() == null
                    ? error.getClass().getSimpleName() : error.getMessage();
            return null;
        }
    }

    public static int frameKind(byte[] envelope) {
        if (envelope == null || envelope.length < 19) return 0;
        return envelope[6] & 0xFF;
    }

    public static int frameRevision(byte[] envelope) {
        if (envelope == null || envelope.length < 19) return -1;
        return (envelope[11] & 0xFF)
                | ((envelope[12] & 0xFF) << 8)
                | ((envelope[13] & 0xFF) << 16)
                | ((envelope[14] & 0xFF) << 24);
    }

    public static String lastError() {
        return lastError;
    }

    private static String lastError = "";

    private SceneCodec() {
    }
}
