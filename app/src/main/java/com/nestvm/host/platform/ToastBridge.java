package com.nestvm.host.platform;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.runtime.BridgeBufferReader;
import com.nestvm.host.runtime.BridgePump;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.widget.Toast;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * 宿主 Toast 桥：guest builtin {@code android.widget.Toast.show()} 经 VM 队列
 * （hostbridge/toast_bridge.cc）→ {@link NativeBridge#nativeToastTake()} 取出，在宿主
 * 主线程用真 {@link Toast#makeText} 显示（真系统提示，不伪造）。
 *
 * <p>线格式（小端，见 hostbridge/toast_bridge.h）：i32 duration | str text
 * （str = i32 len + UTF-8）。
 */
public final class ToastBridge {
    private static final String TAG = "NestVmToast";

    private static Thread sThread;

    private ToastBridge() {
    }

    /** 幂等启动（宿主主线程调用）。 */
    public static synchronized void start(Context context) {
        if (sThread != null || context == null) return;
        Context app = context.getApplicationContext();
        final Context ctx = app != null ? app : context;
        final Handler main = new Handler(Looper.getMainLooper());
        sThread = BridgePump.start("nestvm-toast", NativeBridge::nativeToastTake,
                request -> dispatch(ctx, main, request));
    }

    private static void dispatch(Context ctx, Handler main, byte[] req) {
        try {
            ByteBuffer b = ByteBuffer.wrap(req).order(ByteOrder.LITTLE_ENDIAN);
            int duration = b.getInt();
            String text = BridgeBufferReader.readUtf8(b);
            if (text.isEmpty()) text = "(guest toast)";
            final String shown = text;
            final int dur = duration == Toast.LENGTH_LONG
                    ? Toast.LENGTH_LONG : Toast.LENGTH_SHORT;
            main.post(() -> Toast.makeText(ctx, shown, dur).show());
            Log.i(TAG, "toast [" + shown + "] duration=" + dur);
        } catch (Throwable t) {
            Log.w(TAG, "dispatch failed", t);
        }
    }

}
