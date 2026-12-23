package com.nestvm.host.runtime;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.RouteInfo;
import android.net.wifi.WifiInfo;
import android.net.wifi.WifiManager;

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
    public final String ssid;
    public final String bssid;
    public final String ipv4;
    public final String gateway;
    public final String dns;
    public final String mac;

    private NetworkInfoSnapshot(boolean connected, String transportLabel, String ssid,
                                String bssid, String ipv4, String gateway, String dns,
                                String mac) {
        this.connected = connected;
        this.transportLabel = transportLabel;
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
                        wifiTransport = true;
                    } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR)) {
                        transport = "移动网络";
                    } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET)) {
                        transport = "以太网";
                    } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) {
                        transport = "VPN";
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
        return new NetworkInfoSnapshot(connected, transport, ssid, bssid,
                ipv4, gateway, dns, mac);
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
