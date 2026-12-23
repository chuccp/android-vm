package com.nestvm.host.scene.model;

/** Immutable scene resource payload. */
public final class SceneResource {
    public int processId;
    public int resourceId;
    public int generation;
    public long contentHash;
    public int kind;
    public final int[] dimensions = new int[2];
    public float density;
    public int colorSpace;
    public byte[] bytes;
}
