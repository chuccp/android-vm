package com.nestvm.host.scene;

import android.os.Handler;
import android.os.Looper;

import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.atomic.AtomicInteger;

/**
 * Guest WebView JS dialog result channel (host WebChromeClient -> guest
 * JsResult/JsPromptResult callbacks -> host WebView result).
 */
public final class WebViewDialogBridge {
    public interface Result {
        void confirm(String value);
        void cancel();
    }

    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static final AtomicInteger NEXT_TOKEN = new AtomicInteger(1);
    private static final Map<Integer, Result> PENDING = new ConcurrentHashMap<>();

    private WebViewDialogBridge() {
    }

    public static int register(Result result) {
        int token = NEXT_TOKEN.getAndIncrement();
        if (token <= 0) token = NEXT_TOKEN.getAndIncrement();
        PENDING.put(token, result);
        return token;
    }

    /** Called from guest VM through HostObjectBridge.invokeStatic. */
    public static void resolveJsResult(final int token, final int action, final String value) {
        final Result result = PENDING.remove(token);
        if (result == null) return;
        MAIN.post(() -> {
            try {
                if (action == 1) result.confirm(value);
                else result.cancel();
            } catch (Throwable ignored) {
            }
        });
    }
}
