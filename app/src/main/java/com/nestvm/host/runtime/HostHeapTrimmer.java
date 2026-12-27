package com.nestvm.host.runtime;

import com.nestvm.host.NativeBridge;

import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;

/**
 * 宿主侧内存归还：GC 回收 Scene/Bitmap 等 Java 大对象 + VMRuntime.trimHeap
 * 归还 ART 空闲大对象页 + 触发 native allocator 归还空闲 slab。
 * 必须在普通后台线程执行，不能放进 guest safepoint/挂起钩子（那里持有 VM 锁，
 * 同步分配器操作可能与暂停线程死锁）。
 */
public final class HostHeapTrimmer {
    private static final ScheduledExecutorService EXEC =
            Executors.newSingleThreadScheduledExecutor(r -> {
                Thread t = new Thread(r, "nestvm-host-trim");
                t.setDaemon(true);
                return t;
            });

    private HostHeapTrimmer() {
    }

    public static void trimNow() {
        try {
            Runtime.getRuntime().gc();
        } catch (Throwable ignored) {
        }
        try {
            Class<?> vr = Class.forName("dalvik.system.VMRuntime");
            Object rt = vr.getMethod("getRuntime").invoke(null);
            vr.getMethod("trimHeap").invoke(rt);
        } catch (Throwable ignored) {
        }
        try {
            NativeBridge.nativePurgeHostAllocator();
        } catch (Throwable ignored) {
        }
    }

    public static void schedule(long delayMs) {
        if (delayMs < 0) delayMs = 0;
        try {
            EXEC.schedule(HostHeapTrimmer::trimNow, delayMs, TimeUnit.MILLISECONDS);
        } catch (Throwable ignored) {
        }
    }
}
