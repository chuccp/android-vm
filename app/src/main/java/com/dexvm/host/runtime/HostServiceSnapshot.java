package com.dexvm.host.runtime;

import android.annotation.SuppressLint;
import android.content.Context;

import com.dexvm.host.NativeBridge;

/** Publishes optional host service values consumed by guest framework adapters. */
public final class HostServiceSnapshot {
    private static volatile int[] windowInsets = new int[5];

    private HostServiceSnapshot() {
    }

    public static void updateWindowInsets(android.view.WindowInsets insets) {
        if (insets == null) return;
        int left = insets.getSystemWindowInsetLeft();
        int top = insets.getSystemWindowInsetTop();
        int right = insets.getSystemWindowInsetRight();
        int bottom = insets.getSystemWindowInsetBottom();
        int imeBottom = android.os.Build.VERSION.SDK_INT >= 30
                ? insets.getInsets(android.view.WindowInsets.Type.ime()).bottom : 0;
        windowInsets = new int[] {left, top, right, bottom, imeBottom};
    }

    // Every protected probe below is optional and already guarded by the outer catch.
    @SuppressLint("MissingPermission")
    public static void push(Context context) {
        StringBuilder values = new StringBuilder();
        appendTelephony(context, values);
        appendBluetooth(context, values);
        appendUiMode(context, values);
        appendWindowInsets(values);
        appendLocale(values);
        appendDisplay(context, values);
        try {
            NativeBridge.nativeSetHostValues(values.toString());
        } catch (Throwable ignored) {
        }
    }

    // guest 逻辑密度跟随宿主（core/guest_metrics.h 读 display.*；缺省回退 2.0/320）。
    private static void appendDisplay(Context context, StringBuilder values) {
        try {
            android.util.DisplayMetrics metrics = context.getResources().getDisplayMetrics();
            values.append("display.density=").append(metrics.density).append('\n');
            values.append("display.densityDpi=").append(metrics.densityDpi).append('\n');
            values.append("display.scaledDensity=").append(metrics.scaledDensity).append('\n');
            values.append("display.xdpi=").append(metrics.xdpi).append('\n');
            values.append("display.ydpi=").append(metrics.ydpi).append('\n');
        } catch (Throwable ignored) {
        }
    }

    @SuppressLint("MissingPermission")
    private static void appendTelephony(Context context, StringBuilder values) {
        try {
            android.telephony.TelephonyManager manager =
                    (android.telephony.TelephonyManager)
                            context.getSystemService(Context.TELEPHONY_SERVICE);
            if (manager == null) return;
            String[][] strings = {
                    {"telephony.networkOperator", manager.getNetworkOperator()},
                    {"telephony.networkOperatorName", manager.getNetworkOperatorName()},
                    {"telephony.simOperator", manager.getSimOperator()},
                    {"telephony.simOperatorName", manager.getSimOperatorName()},
                    {"telephony.simCountryIso", manager.getSimCountryIso()},
                    {"telephony.networkCountryIso", manager.getNetworkCountryIso()},
                    {"telephony.deviceSoftwareVersion", manager.getDeviceSoftwareVersion()},
            };
            for (String[] entry : strings) {
                if (entry[1] != null) {
                    values.append(entry[0]).append('=').append(entry[1]).append('\n');
                }
            }
            values.append("telephony.phoneType=").append(manager.getPhoneType()).append('\n');
            values.append("telephony.simState=").append(manager.getSimState()).append('\n');
            values.append("telephony.networkType=").append(manager.getNetworkType()).append('\n');
            values.append("telephony.dataState=").append(manager.getDataState()).append('\n');
            values.append("telephony.networkRoaming=")
                    .append(manager.isNetworkRoaming() ? 1 : 0).append('\n');
            values.append("telephony.phoneCount=").append(manager.getPhoneCount()).append('\n');
        } catch (Throwable ignored) {
        }
    }

    @SuppressLint("MissingPermission")
    private static void appendBluetooth(Context context, StringBuilder values) {
        try {
            android.bluetooth.BluetoothManager manager =
                    (android.bluetooth.BluetoothManager)
                            context.getSystemService(Context.BLUETOOTH_SERVICE);
            android.bluetooth.BluetoothAdapter adapter =
                    manager != null ? manager.getAdapter() : null;
            if (adapter == null) {
                values.append("bluetooth.available=0\n");
                return;
            }
            values.append("bluetooth.available=1\n");
            try {
                values.append("bluetooth.enabled=")
                        .append(adapter.isEnabled() ? 1 : 0).append('\n');
            } catch (Throwable ignored) {
                values.append("bluetooth.enabled=0\n");
            }
            try {
                String name = adapter.getName();
                if (name != null) {
                    values.append("bluetooth.name=")
                            .append(sanitize(name)).append('\n');
                }
            } catch (Throwable ignored) {
            }
            try {
                String address = adapter.getAddress();
                if (address != null) {
                    values.append("bluetooth.address=")
                            .append(sanitize(address)).append('\n');
                }
            } catch (Throwable ignored) {
            }
            appendBondedDevices(adapter, values);
        } catch (Throwable ignored) {
        }
    }

    @SuppressLint("MissingPermission")
    private static void appendBondedDevices(android.bluetooth.BluetoothAdapter adapter,
                                            StringBuilder values) {
        try {
            java.util.Set<android.bluetooth.BluetoothDevice> bonded =
                    adapter.getBondedDevices();
            StringBuilder devices = new StringBuilder();
            if (bonded != null) {
                for (android.bluetooth.BluetoothDevice device : bonded) {
                    String name = device.getName() == null
                            ? "" : sanitize(device.getName());
                    String address = device.getAddress() == null
                            ? "" : device.getAddress();
                    int major = 0;
                    try {
                        android.bluetooth.BluetoothClass cls =
                                device.getBluetoothClass();
                        if (cls != null) major = cls.getMajorDeviceClass();
                    } catch (Throwable ignored) {
                    }
                    if (devices.length() > 0) devices.append(';');
                    devices.append(name).append('|').append(address).append('|').append(major);
                }
            }
            values.append("bluetooth.devices=").append(devices).append('\n');
        } catch (Throwable ignored) {
        }
    }

    private static void appendUiMode(Context context, StringBuilder values) {
        try {
            android.app.UiModeManager manager = (android.app.UiModeManager)
                    context.getSystemService(Context.UI_MODE_SERVICE);
            if (manager != null) {
                values.append("uimode.currentModeType=")
                        .append(manager.getCurrentModeType()).append('\n');
                values.append("uimode.nightMode=")
                        .append(manager.getNightMode()).append('\n');
            }
        } catch (Throwable ignored) {
        }
    }

    private static void appendWindowInsets(StringBuilder values) {
        int[] current = windowInsets;
        values.append("window.insetsLeft=").append(current[0]).append('\n');
        values.append("window.insetsTop=").append(current[1]).append('\n');
        values.append("window.insetsRight=").append(current[2]).append('\n');
        values.append("window.insetsBottom=").append(current[3]).append('\n');
        values.append("window.imeBottom=").append(current[4]).append('\n');
    }

    private static void appendLocale(StringBuilder values) {
        java.util.Locale locale = java.util.Locale.getDefault();
        values.append("locale.language=").append(locale.getLanguage()).append('\n');
        values.append("locale.country=").append(locale.getCountry()).append('\n');
        values.append("locale.tag=").append(locale.toLanguageTag()).append('\n');
    }

    private static String sanitize(String value) {
        return value.replace('|', ' ').replace(';', ' ')
                .replace('\n', ' ').replace('\r', ' ');
    }
}
