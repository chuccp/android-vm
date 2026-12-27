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
    // 资源负载支持零拷贝：bytes 为后盾数组（可能是整帧 envelope / 合并帧 blob），
    // 有效区间是 [bytesOffset, bytesOffset + bytesLength)。
    public byte[] bytes;
    public int bytesOffset;
    public int bytesLength;
    // 句柄型负载：native 侧对 >= 256KB 的资源只下发 8 字节句柄，宿主按句柄回取
    // 一次后缓存在 SceneResourcePayloads；0 表示负载内联在本资源里。
    public long handle;

    public boolean hasBytes() {
        return bytes != null && bytesLength > 0;
    }

    /** 无内容哈希时的兜底哈希（仅用于缓存键，避免复制字节）。 */
    public int bytesHash() {
        if (!hasBytes()) return 0;
        int h = 1;
        final int end = bytesOffset + bytesLength;
        for (int i = bytesOffset; i < end; i++) {
            h = 31 * h + bytes[i];
        }
        return h;
    }
}
