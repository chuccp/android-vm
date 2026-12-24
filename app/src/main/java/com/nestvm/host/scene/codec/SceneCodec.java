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
        return decodeFrame(envelope, 0, envelope == null ? 0 : envelope.length);
    }

    public static SceneFrame decodeFrame(byte[] data, int offset, int length) {
        try {
            return new SceneReader().readFrame(data, offset, length);
        } catch (Throwable error) {
            lastError = error.getMessage() == null
                    ? error.getClass().getSimpleName() : error.getMessage();
            return null;
        }
    }

    public static ScenePatch decodePatch(byte[] envelope) {
        return decodePatch(envelope, 0, envelope == null ? 0 : envelope.length);
    }

    public static ScenePatch decodePatch(byte[] data, int offset, int length) {
        try {
            return new SceneReader().readPatch(data, offset, length);
        } catch (Throwable error) {
            lastError = error.getMessage() == null
                    ? error.getClass().getSimpleName() : error.getMessage();
            return null;
        }
    }

    public static int frameKind(byte[] envelope) {
        return envelope == null ? 0 : frameKind(envelope, 0, envelope.length);
    }

    public static int frameKind(byte[] data, int offset, int length) {
        if (data == null || length < 19 || offset < 0 || offset > data.length - length) return 0;
        return data[offset + 6] & 0xFF;
    }

    public static int frameRevision(byte[] envelope) {
        return envelope == null ? -1 : frameRevision(envelope, 0, envelope.length);
    }

    public static int frameRevision(byte[] data, int offset, int length) {
        if (data == null || length < 19 || offset < 0 || offset > data.length - length) return -1;
        return (data[offset + 11] & 0xFF)
                | ((data[offset + 12] & 0xFF) << 8)
                | ((data[offset + 13] & 0xFF) << 16)
                | ((data[offset + 14] & 0xFF) << 24);
    }

    public static String lastError() {
        return lastError;
    }

    private static String lastError = "";

    private SceneCodec() {
    }
}
