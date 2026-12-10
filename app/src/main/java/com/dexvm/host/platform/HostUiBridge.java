package com.dexvm.host.platform;

import android.util.Log;
import android.view.Window;
import android.view.WindowInsetsController;

import com.dexvm.host.HostApplication;
import com.dexvm.host.NativeBridge;
import com.dexvm.host.runtime.BridgePump;
import com.dexvm.host.runtime.GuestSessionGateway;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Applies Guest window and IME requests to the foreground host window. */
public final class HostUiBridge {
    private static final String TAG = "DexVmHostUi";
    private static Thread sThread;

    private HostUiBridge() {}

    public static synchronized void start() {
        if (sThread != null) return;
        sThread = BridgePump.start("dexvm-host-ui", NativeBridge::nativeUiTake,
                HostUiBridge::dispatch);
    }

    private static void dispatch(byte[] request) {
        ByteBuffer buffer = ByteBuffer.wrap(request).order(ByteOrder.LITTLE_ENDIAN);
        int kind = buffer.getInt();
        int first = buffer.getInt();
        int second = buffer.getInt();
        GuestSessionGateway gateway = HostApplication.sessionGateway();
        if (gateway == null) return;
        gateway.runOnUiThread(() -> apply(gateway, kind, first, second));
    }

    private static void apply(GuestSessionGateway gateway, int kind, int first, int second) {
        boolean applied = false;
        try {
            if (kind == 4) {
                applied = gateway.showIme();
            } else if (kind == 5) {
                applied = gateway.hideIme();
            } else {
                Window window = gateway.getWindow();
                WindowInsetsController controller =
                        window == null ? null : window.getInsetsController();
                if (controller != null) {
                    if (kind == 1) {
                        controller.show(first);
                    } else if (kind == 2) {
                        controller.hide(first);
                    } else if (kind == 3) {
                        controller.setSystemBarsAppearance(first, second);
                    }
                    applied = kind >= 1 && kind <= 3;
                }
            }
        } catch (Throwable error) {
            Log.w(TAG, "window request failed kind=" + kind, error);
        } finally {
            NativeBridge.nativeUiApplied(kind, applied);
        }
    }
}
