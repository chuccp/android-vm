package com.nestvm.host.runtime;

import android.annotation.SuppressLint;
import android.content.Context;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.settings.VmSettings;

/** Publishes optional host service values consumed by guest framework adapters. */
public final class HostServiceSnapshot {
    private static final Object PUSH_LOCK = new Object();
    private static volatile int[] windowInsets = new int[5];

    private HostServiceSnapshot() {
    }

    public static void updateWindowInsets(android.view.WindowInsets insets) {
        if (insets == null) return;
        int left = insets.getSystemWindowInsetLeft();
        int top = insets.getSystemWindowInsetTop();
        int right = insets.getSystemWindowInsetRight();
        int bottom = insets.getSystemWindowInsetBottom();
        int imeBottom = 0;
        if (android.os.Build.VERSION.SDK_INT >= 30) {
            imeBottom = insets.getInsets(android.view.WindowInsets.Type.ime()).bottom;
        }
        // 宿主根布局已按状态栏 inset 给 guest 画面让位（状态栏显示时 guest
        // 窗口从状态栏下方开始，隐藏时占满全屏），因此 guest 内容区顶部 inset
        // 恒为 0，与直装窗口（decorFitsSystemWindows 默认）口径一致，避免重复留白。
        top = 0;
        windowInsets = new int[] {left, top, right, bottom, imeBottom};
    }

    // Every protected probe below is optional and already guarded by the outer catch.
    @SuppressLint("MissingPermission")
    public static void push(Context context) {
        HostGmsBridge.prefetch(context);
        HostGmsBridge.awaitReady(4000);
        synchronized (PUSH_LOCK) {
            StringBuilder values = new StringBuilder();
            appendTelephony(context, values);
            appendBluetooth(context, values);
            appendUiMode(context, values);
            appendWindowInsets(values);
            appendLocale(context, values);
            appendNetwork(context, values);
            appendLocation(context, values);
            appendDisplay(context, values);
            appendFeatures(context, values);
            appendGms(values);
            try {
                NativeBridge.nativeSetHostValues(values.toString());
            } catch (Throwable ignored) {
            }
        }
    }

    // Host PackageManager system features bridge (guest PackageManager.hasSystemFeature).
    private static void appendFeatures(Context context, StringBuilder values) {
        try {
            android.content.pm.FeatureInfo[] features =
                    context.getPackageManager().getSystemAvailableFeatures();
            if (features == null || features.length == 0) return;
            StringBuilder out = new StringBuilder();
            for (android.content.pm.FeatureInfo info : features) {
                String feature = info == null ? null : info.name;
                if (feature == null || feature.isEmpty()) continue;
                if (feature.indexOf('|') >= 0 || feature.indexOf('\n') >= 0) continue;
                if (out.length() > 0) out.append('|');
                out.append(feature);
            }
            if (out.length() > 0) values.append("pm.features=").append(out).append('\n');
        } catch (Throwable ignored) {
        }
    }

    // 宿主 GMS 广告标识桥：guest 无 GMS 包，经宿主真实 AdvertisingIdService 读取。
    private static void appendGms(StringBuilder values) {
        if (!HostGmsBridge.isReady()) return;
        values.append("host.package.com.google.android.gms=1\n");
        values.append("gms.advertising_id=")
                .append(sanitize(HostGmsBridge.getAdvertisingId())).append('\n');
        values.append("gms.limit_ad_tracking=")
                .append(HostGmsBridge.isLimitAdTrackingEnabled() ? 1 : 0).append('\n');
    }

    // guest 逻辑密度跟随宿主（core/runtime_metrics.h 读 display.*；缺省回退 2.0/320）。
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
        try {
            android.content.res.Configuration cfg =
                    context.getResources().getConfiguration();
            values.append("config.screenLayout=").append(cfg.screenLayout).append('\n');
            values.append("config.uiMode=").append(cfg.uiMode).append('\n');
            values.append("config.touchscreen=").append(cfg.touchscreen).append('\n');
            values.append("config.keyboard=").append(cfg.keyboard).append('\n');
            values.append("config.keyboardHidden=").append(cfg.keyboardHidden).append('\n');
            values.append("config.navigation=").append(cfg.navigation).append('\n');
            values.append("config.navigationHidden=").append(cfg.navigationHidden).append('\n');
            android.util.Log.i("NestVmHostCfgDiag", "screenLayout=0x" + Integer.toHexString(cfg.screenLayout)
                    + " uiMode=" + cfg.uiMode + " touch=" + cfg.touchscreen
                    + " keyboard=" + cfg.keyboard + "/" + cfg.keyboardHidden
                    + " nav=" + cfg.navigation + "/" + cfg.navigationHidden);
        } catch (Throwable ignored) {
        }
        try {
            android.content.res.Resources res = context.getResources();
            int statusBarId = res.getIdentifier(
                    "status_bar_height", "dimen", "android");
            int statusBarHeight = windowInsets[1];
            if (statusBarHeight <= 0 && statusBarId != 0) {
                statusBarHeight = res.getDimensionPixelSize(statusBarId);
            }
            if (statusBarHeight > 0) {
                values.append("framework.dimen.status_bar_height=")
                        .append(statusBarHeight).append('\n');
            }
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

    private static void appendLocale(Context context, StringBuilder values) {
        java.util.Locale locale;
        try {
            locale = VmSettings.currentLocale(context);
        } catch (Throwable ignored) {
            locale = java.util.Locale.getDefault();
        }
        values.append("locale.language=").append(locale.getLanguage()).append('\n');
        values.append("locale.country=").append(locale.getCountry()).append('\n');
        values.append("locale.tag=").append(locale.toLanguageTag()).append('\n');
    }

    private static void appendNetwork(Context context, StringBuilder values) {
        NetworkInfoSnapshot net;
        try {
            net = NetworkInfoSnapshot.read(context);
        } catch (Throwable ignored) {
            return;
        }
        values.append("network.connected=").append(net.connected ? 1 : 0).append('\n');
        values.append("network.transport=").append(sanitize(net.transportLabel)).append('\n');
        values.append("network.ssid=").append(sanitize(net.ssid)).append('\n');
        values.append("network.bssid=").append(sanitize(net.bssid)).append('\n');
        values.append("network.mac=").append(sanitize(net.mac)).append('\n');
        values.append("network.ipv4=").append(sanitize(net.ipv4)).append('\n');
        values.append("network.gateway=").append(sanitize(net.gateway)).append('\n');
        values.append("network.dns=").append(sanitize(net.dns)).append('\n');
    }

    private static void appendLocation(Context context, StringBuilder values) {
        LocationInfoSnapshot loc;
        try {
            loc = LocationInfoSnapshot.read(context);
        } catch (Throwable ignored) {
            return;
        }
        values.append("location.enabled=").append(loc.locationEnabled ? 1 : 0).append('\n');
        values.append("location.has=").append(loc.hasLocation ? 1 : 0).append('\n');
        values.append("location.provider=").append(sanitize(loc.provider)).append('\n');
        values.append("location.latitude=").append(loc.latitude).append('\n');
        values.append("location.longitude=").append(loc.longitude).append('\n');
        values.append("location.altitude=").append(loc.altitude).append('\n');
        values.append("location.accuracy=").append(loc.accuracy).append('\n');
        values.append("location.time=").append(loc.time).append('\n');
    }

    private static String sanitize(String value) {
        return value.replace('|', ' ').replace(';', ' ')
                .replace('\n', ' ').replace('\r', ' ');
    }
}
