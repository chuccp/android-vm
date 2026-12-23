package com.coke.target;

import android.content.Context;
import android.util.Log;

import java.util.concurrent.atomic.AtomicInteger;

/** Ordered completion probes executed inside the Guest target APK. */
final class RuntimeCompletionProbe {
    private static final String TAG = "NestVmCompletionProbe";

    interface Check {
        void run() throws Throwable;
    }

    private RuntimeCompletionProbe() {}

    static void runAsync(Context context) {
        new Thread(() -> run(context), "RuntimeCompletionProbe").start();
    }

    static void run(Context context) {
        passCount.set(0);
        gapCount.set(0);
        failCount.set(0);
        Log.i(TAG, "START");
        domain("a64", RuntimeA64Probe::run, failCount);
        domain("vfs", () -> RuntimeVfsProbe.run(context), failCount);
        domain("thread-jni", RuntimeThreadJniProbe::run, failCount);
        domain("elf", RuntimeElfProbe::run, failCount);
        domain("graphics", () -> RuntimeGraphicsProbe.run(context), failCount);
        domain("platform", () -> RuntimePlatformProbe.run(context), failCount);
        domain("input-ui", () -> RuntimeInputUiProbe.run(context), failCount);
        domain("service", () -> RuntimeServiceProbe.run(context), failCount);
        domain("large-app", RuntimeLargeAppProbe::run, failCount);

        Log.i(TAG, "SUMMARY pass=" + passCount.get() + " gap=" + gapCount.get()
                + " fail=" + failCount.get());
    }

    static void check(String id, Check check) {
        try {
            check.run();
            passCount.incrementAndGet();
            Log.i(TAG, "RESULT id=" + id + " status=PASS");
        } catch (Throwable error) {
            failCount.incrementAndGet();
            Log.e(TAG, "RESULT id=" + id + " status=FAIL detail="
                    + error);
        }
    }

    static void gap(String id, String detail) {
        gapCount.incrementAndGet();
        Log.w(TAG, "RESULT id=" + id + " status=GAP detail=" + detail);
    }

    static void checkGap(String id, Check check) {
        try {
            check.run();
            passCount.incrementAndGet();
            Log.i(TAG, "RESULT id=" + id + " status=PASS");
        } catch (Throwable error) {
            gapCount.incrementAndGet();
            Log.w(TAG, "RESULT id=" + id + " status=GAP detail="
                    + error.getClass().getName() + ":" + error.getMessage());
        }
    }

    static void expect(int actual, int expected) {
        if (actual != expected) {
            Log.e(TAG, "ASSERT expected=" + expected + " actual=" + actual);
            throw new AssertionError("expected=" + expected + " actual=" + actual);
        }
    }

    static void expect(long actual, long expected) {
        if (actual != expected) {
            Log.e(TAG, "ASSERT expected=" + expected + " actual=" + actual);
            throw new AssertionError("expected=" + expected + " actual=" + actual);
        }
    }

    private static void domain(String name, Check check, AtomicInteger failed) {
        try {
            check.run();
        } catch (Throwable error) {
            failed.incrementAndGet();
            Log.e(TAG, "RESULT id=" + name + ".domain status=FAIL detail="
                    + error);
        }
    }

    private static final AtomicInteger passCount = new AtomicInteger();
    private static final AtomicInteger gapCount = new AtomicInteger();
    private static final AtomicInteger failCount = new AtomicInteger();
}
