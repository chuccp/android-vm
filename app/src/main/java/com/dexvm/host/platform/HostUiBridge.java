package com.dexvm.host.platform;

import android.app.Activity;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.View;
import android.view.Window;
import android.view.WindowInsetsController;

import com.dexvm.host.HostApplication;
import com.dexvm.host.NativeBridge;
import com.dexvm.host.runtime.BridgePump;
import com.dexvm.host.runtime.GuestSessionGateway;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Narrow bridge for real Android UI and Activity main-thread operations. */
public final class HostUiBridge {
    private static final String TAG = "DexVmHostUi";
    private static Thread sThread;
    private static volatile Activity sActivity;
    private static volatile Handler sMainHandler;

    private HostUiBridge() {
    }

    public static synchronized void install(Activity activity) {
        sActivity = activity;
        sMainHandler = new Handler(Looper.getMainLooper());
        HostObjectBridge.install(activity);
        HostObjectBridge.start();
    }

    public static void warmUp() throws Exception {
        HostObjectBridge.warmUp();
    }

    public static long bindActivity() {
        return HostObjectBridge.bindActivity();
    }

    public static String activityClassName(long handle) {
        return HostObjectBridge.activityClassName(handle);
    }

    public static void releaseActivity(long handle) {
        HostObjectBridge.releaseActivity(handle);
    }

    public static android.view.WindowManager getHostWindowManager() {
        return HostObjectBridge.getHostWindowManager();
    }

    public static android.media.AudioManager getHostAudioManager() {
        return HostObjectBridge.getHostAudioManager();
    }

    public static long createView(String className) throws Exception {
        return HostObjectBridge.createView(className);
    }

    public static void setText(long handle, String text) throws Exception {
        HostObjectBridge.setText(handle, text);
    }

    public static String getText(long handle) throws Exception {
        return HostObjectBridge.getText(handle);
    }

    public static void setTextStyle(long handle, int style) throws Exception {
        HostObjectBridge.setTextStyle(handle, style);
    }

    public static void releaseButton(long handle) throws Exception {
        HostObjectBridge.releaseButton(handle);
    }

    public static View hostView(long handle) {
        return HostObjectBridge.hostView(handle);
    }

    public static long handleForObject(Object value) {
        return HostObjectBridge.handleForObject(value);
    }

    public static void setViewId(long handle, int id) throws Exception {
        HostObjectBridge.setViewId(handle, id);
    }

    public static long findViewId(int id) {
        return HostObjectBridge.findViewId(id);
    }

    public static synchronized void start() {
        if (sThread != null) return;
        sThread = BridgePump.start(
                "dexvm-host-ui", NativeBridge::nativeUiTake,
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

    private static void apply(GuestSessionGateway gateway, int kind,
                              int first, int second) {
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
