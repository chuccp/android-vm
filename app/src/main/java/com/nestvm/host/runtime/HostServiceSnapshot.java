package com.nestvm.host.runtime;

import android.annotation.SuppressLint;
import android.content.Context;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.settings.VmSettings;

/** Publishes optional host service values consumed by guest framework adapters. */
public final class HostServiceSnapshot {
    private static final Object PUSH_LOCK = new Object();
    private static volatile int[] windowInsets = new int[5];
    // 16 个窗口 inset 明细（手势/强制手势/可点击/稳定）+ 状态栏/导航栏可见性。
    private static volatile int[] windowInsetDetail = new int[18];
    private static volatile boolean guestStatusBarVisible = true;
    private static volatile boolean guestNavigationBarVisible = true;
    private static volatile int statusBarHeightPx;
    private static volatile int navigationBarHeightPx;

    private HostServiceSnapshot() {
    }

    /** Guest 请求 show/hide 系统栏时同步可见性，供窗口 WindowInsets 口径计算。 */
    public static void setGuestSystemBars(boolean statusVisible, boolean navigationVisible) {
        guestStatusBarVisible = statusVisible;
        guestNavigationBarVisible = navigationVisible;
        int[] current = windowInsetDetail;
        if (current != null && current.length >= 18) {
            int[] copy = current.clone();
            copy[16] = statusVisible ? 1 : 0;
            copy[17] = navigationVisible ? 1 : 0;
            windowInsetDetail = copy;
        }
    }

    private static int dimenPx(Context context, String name, int fallback) {
        if (context == null || context.getResources() == null) return fallback;
        try {
            int id = context.getResources().getIdentifier(name, "dimen", "android");
            if (id != 0) {
                int value = context.getResources().getDimensionPixelSize(id);
                if (value > 0) return value;
            }
        } catch (Throwable ignored) {
        }
        return fallback;
    }

    public static void updateWindowInsets(Context context, android.view.WindowInsets insets) {
        if (insets == null) return;
        statusBarHeightPx = dimenPx(context, "status_bar_height", statusBarHeightPx);
        navigationBarHeightPx =
                dimenPx(context, "navigation_bar_height", navigationBarHeightPx);
        int left = insets.getSystemWindowInsetLeft();
        int right = insets.getSystemWindowInsetRight();
        int imeBottom = 0;
        int[] detail = new int[18];
        if (android.os.Build.VERSION.SDK_INT >= 30) {
            imeBottom = insets.getInsets(android.view.WindowInsets.Type.ime()).bottom;
            android.graphics.Insets gesture = insets.getInsetsIgnoringVisibility(
                    android.view.WindowInsets.Type.systemGestures());
            android.graphics.Insets mandatory = insets.getInsetsIgnoringVisibility(
                    android.view.WindowInsets.Type.mandatorySystemGestures());
            android.graphics.Insets tappable = insets.getInsetsIgnoringVisibility(
                    android.view.WindowInsets.Type.tappableElement());
            android.graphics.Insets stable = insets.getInsetsIgnoringVisibility(
                    android.view.WindowInsets.Type.systemBars());
            detail[0] = gesture.left;
            detail[1] = gesture.top;
            detail[2] = gesture.right;
            detail[3] = gesture.bottom;
            detail[4] = mandatory.left;
            detail[5] = mandatory.top;
            detail[6] = mandatory.right;
            detail[7] = mandatory.bottom;
            detail[8] = tappable.left;
            detail[9] = tappable.top;
            detail[10] = tappable.right;
            detail[11] = tappable.bottom;
            detail[12] = stable.left;
            detail[13] = stable.top;
            detail[14] = stable.right;
            detail[15] = stable.bottom;
        }
        detail[16] = guestStatusBarVisible ? 1 : 0;
        detail[17] = guestNavigationBarVisible ? 1 : 0;
        // Guest 视口始终是全屏显示器：宿主只是隐藏自己的导航栏并曾把状态栏
        // 让位给 guest 自绘，但不能把宿主根布局 insets 直接当作 guest 窗口
        // insets。这里按 guest 自身的系统栏可见性下发真实系统栏尺寸，使
        // View.getRootWindowInsets()/onApplyWindowInsets 与直装口径一致。
        int top = guestStatusBarVisible ? statusBarHeightPx : 0;
        int navigationBottom = guestNavigationBarVisible ? navigationBarHeightPx : 0;
        int bottom = Math.max(navigationBottom, imeBottom);
        windowInsets = new int[] {left, top, right, bottom, imeBottom};
        windowInsetDetail = detail;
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
            appendAudio(context, values);
            appendUiMode(context, values);
            appendFrameworkConfig(context, values);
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

    // 宿主 framework 资源配置（含 RRO overlay 生效值）桥：guest 资源表本身只读
    // 基础 framework-res.apk，不包含运行时 overlay 对配置布尔值的覆盖，这里把
    // 与控件/主题语义相关的最终配置值按 resource id 下发，供资源查表按 id 覆盖。
    private static void appendFrameworkConfig(Context context, StringBuilder values) {
        if (context == null || context.getResources() == null) return;
        try {
            android.content.res.Resources res = context.getResources();
            int id = res.getIdentifier("config_buttonTextAllCaps", "bool", "android");
            if (id != 0) {
                boolean enabled = res.getBoolean(id);
                values.append("framework.res.").append(id).append("=0x12:")
                        .append(enabled ? 1 : 0).append('\n');
            }
        } catch (Throwable ignored) {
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
            int navBarId = res.getIdentifier(
                    "navigation_bar_height", "dimen", "android");
            if (navBarId != 0) {
                int navBarHeight = res.getDimensionPixelSize(navBarId);
                if (navBarHeight > 0) {
                    values.append("framework.dimen.navigation_bar_height=")
                            .append(navBarHeight).append('\n');
                }
            }
        } catch (Throwable ignored) {
        }
    }

    @SuppressLint("MissingPermission")
    private static interface TelephonyGetter {
        String get();
    }

    private static void appendTelephonyString(StringBuilder values, String key,
                                              TelephonyGetter getter) {
        try {
            String v = getter.get();
            if (v != null) {
                values.append("telephony.").append(key).append('=')
                        .append(sanitize(v)).append('\n');
            }
        } catch (Throwable ignored) {
            // 单个字段因权限/设备能力受限不应影响其它 Telephony 字段投影。
        }
    }

    private static void appendTelephonyInt(StringBuilder values, String key,
                                           TelephonyGetter getter) {
        try {
            String v = getter.get();
            if (v != null) {
                values.append("telephony.").append(key).append('=').append(v).append('\n');
            }
        } catch (Throwable ignored) {
        }
    }

    // 宿主 Telephony 能力投影：guest TelephonyManager 据此返回宿主真实值
    // （号码/运营商/SIM 状态/网络类型）。无权限或字段不可得时缺省，由 guest
    // 按 AOSP 语义回退 null/默认值，不伪造。
    private static void appendTelephony(Context context, StringBuilder values) {
        try {
            android.telephony.TelephonyManager manager =
                    (android.telephony.TelephonyManager)
                            context.getSystemService(Context.TELEPHONY_SERVICE);
            if (manager == null) return;
            appendTelephonyString(values, "networkOperator", manager::getNetworkOperator);
            appendTelephonyString(values, "networkOperatorName", manager::getNetworkOperatorName);
            appendTelephonyString(values, "simOperator", manager::getSimOperator);
            appendTelephonyString(values, "simOperatorName", manager::getSimOperatorName);
            appendTelephonyString(values, "simCountryIso", manager::getSimCountryIso);
            appendTelephonyString(values, "networkCountryIso", manager::getNetworkCountryIso);
            appendTelephonyString(values, "deviceSoftwareVersion", manager::getDeviceSoftwareVersion);
            appendTelephonyString(values, "line1Number", manager::getLine1Number);
            appendTelephonyString(values, "voiceMailNumber", manager::getVoiceMailNumber);
            appendTelephonyString(values, "deviceId",
                    () -> manager.getDeviceId());
            appendTelephonyString(values, "imei", manager::getImei);
            appendTelephonyString(values, "meid", manager::getMeid);
            appendTelephonyString(values, "subscriberId", manager::getSubscriberId);
            appendTelephonyString(values, "simSerialNumber", manager::getSimSerialNumber);
            appendTelephonyInt(values, "phoneType", () -> String.valueOf(manager.getPhoneType()));
            appendTelephonyInt(values, "simState", () -> String.valueOf(manager.getSimState()));
            appendTelephonyInt(values, "networkType", () -> String.valueOf(manager.getNetworkType()));
            appendTelephonyInt(values, "dataState", () -> String.valueOf(manager.getDataState()));
            appendTelephonyInt(values, "networkRoaming",
                    () -> manager.isNetworkRoaming() ? "1" : "0");
            appendTelephonyInt(values, "phoneCount", () -> String.valueOf(manager.getPhoneCount()));
            appendTelephonyInt(values, "simCount", () -> String.valueOf(manager.getPhoneCount()));
            appendTelephonyInt(values, "dataEnabled", () -> manager.isDataEnabled() ? "1" : "0");
            appendTelephonyInt(values, "iccCard", () -> manager.hasIccCard() ? "1" : "0");
        } catch (Throwable ignored) {
        }
    }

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
            int headsetState = 0;
            int a2dpState = 0;
            try {
                headsetState = adapter.getProfileConnectionState(
                        android.bluetooth.BluetoothProfile.HEADSET);
            } catch (Throwable ignored) {
            }
            try {
                a2dpState = adapter.getProfileConnectionState(
                        android.bluetooth.BluetoothProfile.A2DP);
            } catch (Throwable ignored) {
            }
            values.append("bluetooth.headsetState=").append(headsetState).append('\n');
            values.append("bluetooth.a2dpState=").append(a2dpState).append('\n');
        } catch (Throwable ignored) {
        }
    }

    // 宿主音频路由/设备桥：guest AudioManager.getDevices / isBluetoothA2dpOn 等
    // 直接读取宿主真实设备表（含蓝牙 A2DP/SCO、有线耳机、内置扬声器/麦克风），
    // 输出仍由宿主 AAudio 按系统当前媒体路由发声。
    @SuppressLint("MissingPermission")
    private static void appendAudio(Context context, StringBuilder values) {
        try {
            android.media.AudioManager manager = (android.media.AudioManager)
                    context.getSystemService(Context.AUDIO_SERVICE);
            if (manager == null) return;
            boolean a2dpOn = false;
            boolean scoOn = false;
            boolean wiredOn = false;
            boolean speakerOn = false;
            boolean musicActive = false;
            try { a2dpOn = manager.isBluetoothA2dpOn(); } catch (Throwable ignored) {}
            try { scoOn = manager.isBluetoothScoOn(); } catch (Throwable ignored) {}
            try { wiredOn = manager.isWiredHeadsetOn(); } catch (Throwable ignored) {}
            try { speakerOn = manager.isSpeakerphoneOn(); } catch (Throwable ignored) {}
            try { musicActive = manager.isMusicActive(); } catch (Throwable ignored) {}
            values.append("audio.bluetoothA2dpOn=").append(a2dpOn ? 1 : 0).append('\n');
            values.append("audio.bluetoothScoOn=").append(scoOn ? 1 : 0).append('\n');
            values.append("audio.wiredHeadsetOn=").append(wiredOn ? 1 : 0).append('\n');
            values.append("audio.speakerphoneOn=").append(speakerOn ? 1 : 0).append('\n');
            values.append("audio.musicActive=").append(musicActive ? 1 : 0).append('\n');
            StringBuilder devices = new StringBuilder();
            try {
                android.media.AudioDeviceInfo[] list =
                        manager.getDevices(android.media.AudioManager.GET_DEVICES_ALL);
                if (list != null) {
                    for (android.media.AudioDeviceInfo d : list) {
                        if (d == null) continue;
                        if (devices.length() > 0) devices.append(';');
                        CharSequence name = d.getProductName();
                        String address = d.getAddress();
                        devices.append(d.getId()).append('|')
                                .append(d.getType()).append('|')
                                .append(d.isSource() ? 1 : 0).append('|')
                                .append(d.isSink() ? 1 : 0).append('|')
                                .append(sanitize(name == null ? "" : name.toString())).append('|')
                                .append(sanitize(address == null ? "" : address));
                    }
                }
            } catch (Throwable ignored) {
            }
            values.append("audio.devices=").append(devices).append('\n');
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
        int[] detail = windowInsetDetail;
        if (detail != null && detail.length >= 18) {
            values.append("window.systemGestureLeft=").append(detail[0]).append('\n');
            values.append("window.systemGestureTop=").append(detail[1]).append('\n');
            values.append("window.systemGestureRight=").append(detail[2]).append('\n');
            values.append("window.systemGestureBottom=").append(detail[3]).append('\n');
            values.append("window.mandatoryGestureLeft=").append(detail[4]).append('\n');
            values.append("window.mandatoryGestureTop=").append(detail[5]).append('\n');
            values.append("window.mandatoryGestureRight=").append(detail[6]).append('\n');
            values.append("window.mandatoryGestureBottom=").append(detail[7]).append('\n');
            values.append("window.tappableElementLeft=").append(detail[8]).append('\n');
            values.append("window.tappableElementTop=").append(detail[9]).append('\n');
            values.append("window.tappableElementRight=").append(detail[10]).append('\n');
            values.append("window.tappableElementBottom=").append(detail[11]).append('\n');
            values.append("window.stableLeft=").append(detail[12]).append('\n');
            values.append("window.stableTop=").append(detail[13]).append('\n');
            values.append("window.stableRight=").append(detail[14]).append('\n');
            values.append("window.stableBottom=").append(detail[15]).append('\n');
            values.append("window.statusBarVisible=").append(detail[16]).append('\n');
            values.append("window.navigationBarVisible=").append(detail[17]).append('\n');
        }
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
        values.append("locale.script=").append(locale.getScript()).append('\n');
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
        values.append("network.transportType=").append(net.transportType).append('\n');
        values.append("network.subtype=").append(net.subtype).append('\n');
        values.append("network.subtypeName=").append(sanitize(net.subtypeName)).append('\n');
        values.append("network.roaming=").append(net.roaming ? 1 : 0).append('\n');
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
