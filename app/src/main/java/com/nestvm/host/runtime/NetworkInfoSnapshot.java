package com.nestvm.host.runtime;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.RouteInfo;
import android.net.wifi.WifiInfo;
import android.net.wifi.WifiManager;
import android.telephony.TelephonyManager;

import com.nestvm.host.settings.VmSettings;

import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.NetworkInterface;
import java.util.Enumeration;
import java.util.Locale;

/**
 * VM 网络信息快照：宿主网络状态 + VM 内应用实际读取的 Wi-Fi/MAC 值。
 * 宿主侧 Settings 网络信息页和 HostServiceSnapshot 共用同一份口径。
 */
public final class NetworkInfoSnapshot {
    public static final String DEFAULT_SSID = "NestVmWifi";
    public static final String DEFAULT_BSSID = "02:00:00:00:00:00";

    public final boolean connected;
    public final String transportLabel;
    /** 宿主当前默认网络的 AOSP ConnectivityManager.TYPE_*（0=MOBILE、1=WIFI、9=ETHERNET）。 */
    public final int transportType;
    /** 宿主蜂窝数据网络子类型（TelephonyManager.NETWORK_TYPE_*），非蜂窝时为 0。 */
    public final int subtype;
    public final String subtypeName;
    public final boolean roaming;
    public final String ssid;
    public final String bssid;
    public final String ipv4;
    public final String gateway;
    public final String dns;
    public final String mac;

    private NetworkInfoSnapshot(boolean connected, String transportLabel,
                                int transportType, int subtype, String subtypeName,
                                boolean roaming, String ssid,
                                String bssid, String ipv4, String gateway, String dns,
                                String mac) {
        this.connected = connected;
        this.transportLabel = transportLabel;
        this.transportType = transportType;
        this.subtype = subtype;
        this.subtypeName = subtypeName;
        this.roaming = roaming;
        this.ssid = ssid;
        this.bssid = bssid;
        this.ipv4 = ipv4;
        this.gateway = gateway;
        this.dns = dns;
        this.mac = mac;
    }

    public static NetworkInfoSnapshot read(Context context) {
        Context app = context.getApplicationContext();
        boolean connected = false;
        String transport = "未连接";
        String ssid = DEFAULT_SSID;
        String bssid = DEFAULT_BSSID;
        String ipv4 = "不可用";
        String gateway = "不可用";
        String dns = "不可用";
        boolean wifiTransport = false;
        int transportType = ConnectivityManager.TYPE_WIFI;
        int subtype = 0;
        String subtypeName = "";

        try {
            ConnectivityManager cm = (ConnectivityManager)
                    app.getSystemService(Context.CONNECTIVITY_SERVICE);
            if (cm != null) {
                Network active = cm.getActiveNetwork();
                NetworkCapabilities caps = active != null
                        ? cm.getNetworkCapabilities(active) : null;
                if (caps != null) {
                    connected = caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
                            || caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED);
                    if (caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) {
                        transport = "Wi-Fi";
                        transportType = ConnectivityManager.TYPE_WIFI;
                        wifiTransport = true;
                    } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR)) {
                        transport = "移动网络";
                        transportType = ConnectivityManager.TYPE_MOBILE;
                    } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET)) {
                        transport = "以太网";
                        transportType = ConnectivityManager.TYPE_ETHERNET;
                    } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) {
                        transport = "VPN";
                        transportType = ConnectivityManager.TYPE_VPN;
                    } else {
                        transport = "其他网络";
                    }
                }
                LinkProperties lp = active != null ? cm.getLinkProperties(active) : null;
                if (lp != null) {
                    for (android.net.LinkAddress la : lp.getLinkAddresses()) {
                        InetAddress address = la.getAddress();
                        if (address instanceof Inet4Address && !address.isLoopbackAddress()) {
                            ipv4 = address.getHostAddress();
                            break;
                        }
                    }
                    for (RouteInfo route : lp.getRoutes()) {
                        if (route.isDefaultRoute() && route.getGateway() instanceof Inet4Address) {
                            gateway = route.getGateway().getHostAddress();
                            break;
                        }
                    }
                    StringBuilder servers = new StringBuilder();
                    for (InetAddress server : lp.getDnsServers()) {
                        if (server instanceof Inet4Address) {
                            if (servers.length() > 0) servers.append(", ");
                            servers.append(server.getHostAddress());
                        }
                    }
                    if (servers.length() > 0) dns = servers.toString();
                }
            }
        } catch (Throwable ignored) {
        }

        // 蜂窝数据网络子类型投影：NetworkInfo.getSubtype()/TelephonyManager.getNetworkType()
        // 的真实来源。宿主无蜂窝能力时保持 UNKNOWN(0)，不伪造。
        boolean roaming = false;
        try {
            TelephonyManager tm = (TelephonyManager)
                    app.getSystemService(Context.TELEPHONY_SERVICE);
            if (tm != null) {
                int networkType = 0;
                try {
                    networkType = tm.getDataNetworkType();
                } catch (Throwable ignored) {
                }
                if (networkType == 0) {
                    try {
                        networkType = tm.getNetworkType();
                    } catch (Throwable ignored) {
                    }
                }
                subtype = networkType;
                if (networkType != 0) {
                    subtypeName = networkTypeName(networkType);
                }
                try {
                    roaming = tm.isNetworkRoaming();
                } catch (Throwable ignored) {
                }
            }
        } catch (Throwable ignored) {
        }

        if ("不可用".equals(ipv4)) {
            String fallbackIp = fallbackIpv4();
            if (fallbackIp != null) ipv4 = fallbackIp;
        }

        if (wifiTransport) {
            try {
                WifiManager wm = (WifiManager) app.getSystemService(Context.WIFI_SERVICE);
                WifiInfo info = wm != null ? wm.getConnectionInfo() : null;
                if (info != null) {
                    String rawSsid = info.getSSID();
                    if (rawSsid != null) {
                        rawSsid = rawSsid.trim();
                        if (rawSsid.length() >= 2 && rawSsid.startsWith("\"")
                                && rawSsid.endsWith("\"")) {
                            rawSsid = rawSsid.substring(1, rawSsid.length() - 1);
                        }
                        if (!rawSsid.isEmpty()
                                && !"<unknown ssid>".equalsIgnoreCase(rawSsid)
                                && !"0x".equalsIgnoreCase(rawSsid)) {
                            ssid = rawSsid;
                        }
                    }
                    String rawBssid = info.getBSSID();
                    String normalizedBssid = VmSettings.normalizeMac(rawBssid);
                    if (normalizedBssid != null && !normalizedBssid.isEmpty()) {
                        bssid = normalizedBssid.toUpperCase(Locale.ROOT);
                    }
                }
            } catch (Throwable ignored) {
            }
        }

        String mac;
        try {
            String custom = VmSettings.getCustomMac(app);
            if (!custom.isEmpty()) {
                mac = custom;
            } else {
                String hostMac = resolveHostMac(app);
                mac = hostMac != null ? hostMac : VmSettings.DEFAULT_VM_MAC;
            }
        } catch (Throwable ignored) {
            mac = VmSettings.DEFAULT_VM_MAC;
        }
        return new NetworkInfoSnapshot(connected, transport, transportType, subtype,
                subtypeName, roaming, ssid, bssid, ipv4, gateway, dns, mac);
    }


    private static String networkTypeName(int type) {
        switch (type) {
            case TelephonyManager.NETWORK_TYPE_GPRS: return "GPRS";
            case TelephonyManager.NETWORK_TYPE_EDGE: return "EDGE";
            case TelephonyManager.NETWORK_TYPE_UMTS: return "UMTS";
            case TelephonyManager.NETWORK_TYPE_CDMA: return "CDMA";
            case TelephonyManager.NETWORK_TYPE_EVDO_0: return "EVDO_0";
            case TelephonyManager.NETWORK_TYPE_EVDO_A: return "EVDO_A";
            case TelephonyManager.NETWORK_TYPE_1xRTT: return "1xRTT";
            case TelephonyManager.NETWORK_TYPE_HSDPA: return "HSDPA";
            case TelephonyManager.NETWORK_TYPE_HSUPA: return "HSUPA";
            case TelephonyManager.NETWORK_TYPE_HSPA: return "HSPA";
            case TelephonyManager.NETWORK_TYPE_IDEN: return "IDEN";
            case TelephonyManager.NETWORK_TYPE_EVDO_B: return "EVDO_B";
            case TelephonyManager.NETWORK_TYPE_LTE: return "LTE";
            case TelephonyManager.NETWORK_TYPE_EHRPD: return "EHRPD";
            case TelephonyManager.NETWORK_TYPE_HSPAP: return "HSPAP";
            case TelephonyManager.NETWORK_TYPE_GSM: return "GSM";
            case TelephonyManager.NETWORK_TYPE_TD_SCDMA: return "TD_SCDMA";
            case TelephonyManager.NETWORK_TYPE_IWLAN: return "IWLAN";
            case 19: return "LTE_CA";
            case 20: return "NR";
            default: return "";
        }
    }

    /**
     * 尽力读取宿主实际网卡 MAC。Android 6+ 出于隐私保护，WifiInfo 常返回占位值
     * 02:00:00:00:00:00、NetworkInterface 也可能被限制；读不到时返回 null。
     */
    public static String resolveHostMac(Context context) {
        Context app = context.getApplicationContext();
        try {
            WifiManager wm = (WifiManager) app.getSystemService(Context.WIFI_SERVICE);
            WifiInfo info = wm != null ? wm.getConnectionInfo() : null;
            if (info != null) {
                String normalized = VmSettings.normalizeMac(info.getMacAddress());
                if (isUsableMac(normalized)) return normalized;
            }
        } catch (Throwable ignored) {
        }
        String fallback = null;
        try {
            Enumeration<NetworkInterface> interfaces = NetworkInterface.getNetworkInterfaces();
            if (interfaces != null) {
                while (interfaces.hasMoreElements()) {
                    NetworkInterface ni = interfaces.nextElement();
                    if (ni == null || ni.isLoopback()) continue;
                    String name = ni.getName();
                    String normalized = formatMac(ni.getHardwareAddress());
                    if (!isUsableMac(normalized)) continue;
                    if ("wlan0".equals(name) || (name != null && name.startsWith("wlan"))) {
                        return normalized;
                    }
                    if (fallback == null) fallback = normalized;
                }
            }
        } catch (Throwable ignored) {
        }
        return fallback;
    }

    private static boolean isUsableMac(String mac) {
        return mac != null && !mac.isEmpty()
                && !VmSettings.DEFAULT_VM_MAC.equals(mac)
                && !"00:00:00:00:00:00".equals(mac);
    }

    private static String formatMac(byte[] hw) {
        if (hw == null || hw.length != 6) return null;
        StringBuilder out = new StringBuilder(17);
        for (int i = 0; i < hw.length; i++) {
            if (i > 0) out.append(':');
            out.append(String.format(Locale.ROOT, "%02X", hw[i] & 0xFF));
        }
        return out.toString();
    }

    private static String fallbackIpv4() {
        try {
            Enumeration<NetworkInterface> interfaces = NetworkInterface.getNetworkInterfaces();
            if (interfaces == null) return null;
            while (interfaces.hasMoreElements()) {
                NetworkInterface ni = interfaces.nextElement();
                if (ni == null || ni.isLoopback() || !ni.isUp()) continue;
                Enumeration<InetAddress> addresses = ni.getInetAddresses();
                while (addresses.hasMoreElements()) {
                    InetAddress address = addresses.nextElement();
                    if (address instanceof Inet4Address && !address.isLoopbackAddress()) {
                        return address.getHostAddress();
                    }
                }
            }
        } catch (Throwable ignored) {
        }
        return null;
    }
}
