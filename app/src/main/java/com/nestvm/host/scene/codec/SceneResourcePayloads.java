package com.nestvm.host.scene.codec;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.scene.model.SceneResource;

import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.Map;

/**
 * 句柄型场景资源负载的宿主缓存。
 *
 * <p>native 侧对 &gt;= 256KB 的资源负载首次整份下发，之后只下发 8 字节句柄；
 * 宿主按句柄回取后交给解码器。大负载（整屏像素等）**不再长期驻留在 Java
 * 堆里**：只有小负载（&lt;= 512KB，如文本 span/小图）进 LRU 缓存，大负载在
 * 解码时按需从 native 回取一次，解码成 Bitmap/Drawable 后立刻释放字节数组
 * （解码结果由 SceneCanvasRenderer 按 contentHash/资源键缓存）。这样同一份
 * 大资源不再同时占 native + Java 两份（原先各最多 48MB）。
 */
public final class SceneResourcePayloads {
    private static final long MAX_BYTES = 16L << 20;
    private static final int MAX_CACHED_PAYLOAD = 512 * 1024;
    private static final LinkedHashMap<Long, byte[]> STORE =
            new LinkedHashMap<>(16, 0.75f, true);
    private static long bytes;
    private static Runnable missListener;

    private SceneResourcePayloads() {
    }

    /** 句柄在 native 侧也已淘汰时回调（宿主据此请求全量帧）。 */
    public static void setMissListener(Runnable listener) {
        missListener = listener;
    }

    public static void clear() {
        synchronized (STORE) {
            STORE.clear();
            bytes = 0;
        }
    }

    /**
     * 只保留当前场景仍引用的句柄。缓存只做「同一帧/相邻帧复用」的加速，不应比场景
     * 本身的负载活得更久——否则被替换掉的整屏像素会一直占在 ART 大对象空间里。
     */
    public static void retainOnly(java.util.Set<Long> liveHandles) {
        synchronized (STORE) {
            Iterator<Map.Entry<Long, byte[]>> it = STORE.entrySet().iterator();
            while (it.hasNext()) {
                Map.Entry<Long, byte[]> entry = it.next();
                if (liveHandles == null || !liveHandles.contains(entry.getKey())) {
                    bytes -= entry.getValue().length;
                    it.remove();
                }
            }
        }
    }

    public static long cachedBytes() {
        synchronized (STORE) {
            return bytes;
        }
    }

    private static void attach(SceneResource resource, byte[] payload) {
        resource.bytes = payload;
        resource.bytesOffset = 0;
        resource.bytesLength = payload.length;
    }

    /** 把句柄型资源补齐为缓存中已有字节；不触发 JNI 回取（大负载走 ensure）。 */
    public static void resolve(SceneResource resource) {
        if (resource == null || resource.handle == 0 || resource.hasBytes()) return;
        byte[] payload;
        synchronized (STORE) {
            payload = STORE.get(resource.handle);
        }
        if (payload != null) attach(resource, payload);
    }

    /**
     * 解码前按需补齐资源字节。返回 true 表示 resource.bytes 现在可用。
     * 大负载不入缓存：调用方解码完成后应调用 {@link #releaseTransient} 释放
     * Java 侧引用（下一次缓存未命中时再从 native 回取）。
     */
    public static boolean ensure(SceneResource resource) {
        if (resource == null) return false;
        if (resource.hasBytes()) return true;
        if (resource.handle == 0) return false;
        byte[] payload;
        synchronized (STORE) {
            payload = STORE.get(resource.handle);
        }
        if (payload == null) {
            try {
                payload = NativeBridge.nativeGetSceneResourcePayload(resource.handle);
            } catch (Throwable ignored) {
                payload = null;
            }
            if (payload == null || payload.length == 0) {
                runMissListener();
                return false;
            }
            if (payload.length <= MAX_CACHED_PAYLOAD) {
                synchronized (STORE) {
                    byte[] previous = STORE.put(resource.handle, payload);
                    if (previous == null) {
                        bytes += payload.length;
                    } else {
                        bytes -= previous.length;
                    }
                    while (bytes > MAX_BYTES && STORE.size() > 1) {
                        Iterator<Map.Entry<Long, byte[]>> it = STORE.entrySet().iterator();
                        Map.Entry<Long, byte[]> eldest = it.next();
                        bytes -= eldest.getValue().length;
                        it.remove();
                    }
                }
            }
        }
        attach(resource, payload);
        return true;
    }

    /** 释放未被小负载缓存持有的临时字节数组引用（大负载解码后调用）。 */
    public static void releaseTransient(SceneResource resource) {
        if (resource == null || resource.handle == 0 || resource.bytes == null) return;
        synchronized (STORE) {
            if (STORE.get(resource.handle) == resource.bytes) return;
        }
        resource.bytes = null;
        resource.bytesOffset = 0;
        resource.bytesLength = 0;
    }

    private static void runMissListener() {
        Runnable listener = missListener;
        if (listener != null) listener.run();
    }
}
