package com.nestvm.host.runtime;

import android.Manifest;
import android.content.Context;
import android.content.pm.PackageManager;
import android.location.Location;
import android.location.LocationManager;
import android.os.Build;

import com.nestvm.host.settings.VmSettings;

import java.util.Locale;

/**
 * 当前生效的位置信息快照：宿主最近一次定位结果 + 用户在设置页填写的覆盖值。
 * HostServiceSnapshot 会把同一份快照下发给 VM 内的 LocationManager。
 */
public final class LocationInfoSnapshot {
    public final boolean locationEnabled;
    public final boolean permissionGranted;
    public final boolean fineGranted;
    public final boolean hasLocation;
    public final boolean customized;
    /** gps / network / fused / passive */
    public final String provider;
    public final double latitude;
    public final double longitude;
    public final double altitude;
    public final double accuracy;
    public final long time;

    private LocationInfoSnapshot(boolean locationEnabled, boolean permissionGranted,
                                 boolean fineGranted, boolean hasLocation, boolean customized,
                                 String provider, double latitude, double longitude,
                                 double altitude, double accuracy, long time) {
        this.locationEnabled = locationEnabled;
        this.permissionGranted = permissionGranted;
        this.fineGranted = fineGranted;
        this.hasLocation = hasLocation;
        this.customized = customized;
        this.provider = provider;
        this.latitude = latitude;
        this.longitude = longitude;
        this.altitude = altitude;
        this.accuracy = accuracy;
        this.time = time;
    }

    public static LocationInfoSnapshot read(Context context) {
        Context app = context.getApplicationContext();
        boolean fine = app.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION)
                == PackageManager.PERMISSION_GRANTED;
        boolean coarse = app.checkSelfPermission(Manifest.permission.ACCESS_COARSE_LOCATION)
                == PackageManager.PERMISSION_GRANTED;
        boolean granted = fine || coarse;
        boolean enabled = false;
        String provider = "gps";
        double latitude = 0;
        double longitude = 0;
        double altitude = 0;
        double accuracy = 10;
        long time = 0;
        boolean hostHasLocation = false;

        LocationManager lm = (LocationManager) app.getSystemService(Context.LOCATION_SERVICE);
        if (lm != null) {
            try {
                if (Build.VERSION.SDK_INT >= 28) {
                    enabled = lm.isLocationEnabled();
                } else {
                    enabled = lm.isProviderEnabled(LocationManager.GPS_PROVIDER)
                            || lm.isProviderEnabled(LocationManager.NETWORK_PROVIDER);
                }
            } catch (Throwable ignored) {
            }
            if (granted) {
                Location best = null;
                String[] providers = {"fused", "gps", "network", "passive"};
                for (String name : providers) {
                    try {
                        Location location = lm.getLastKnownLocation(name);
                        if (location != null && (best == null || location.getTime() > best.getTime())) {
                            best = location;
                            provider = name;
                        }
                    } catch (Throwable ignored) {
                    }
                }
                if (best != null) {
                    hostHasLocation = true;
                    latitude = best.getLatitude();
                    longitude = best.getLongitude();
                    altitude = best.hasAltitude() ? best.getAltitude() : 0;
                    accuracy = (best.hasAccuracy() && best.getAccuracy() > 0f
                            && best.getAccuracy() < 10000f) ? best.getAccuracy() : 10f;
                    time = best.getTime();
                }
            }
        }

        VmSettings.LocationOverrides overrides = VmSettings.getLocationOverrides(app);
        boolean customized = !overrides.isEmpty();
        if (overrides.enabled != null) enabled = overrides.enabled;
        if (!overrides.provider.isEmpty()) provider = overrides.provider;
        if (overrides.latitude != null) latitude = overrides.latitude;
        if (overrides.longitude != null) longitude = overrides.longitude;
        if (overrides.altitude != null) altitude = overrides.altitude;
        if (overrides.accuracy != null) accuracy = overrides.accuracy;
        if (overrides.time != null) time = overrides.time;

        boolean hasLocation = hostHasLocation || customized;
        if (!hasLocation) time = 0;
        return new LocationInfoSnapshot(enabled, granted, fine, hasLocation, customized,
                provider, latitude, longitude, altitude, accuracy, time);
    }

    public static String providerLabel(String provider) {
        if ("gps".equals(provider)) return "GPS";
        if ("network".equals(provider)) return "网络定位";
        if ("passive".equals(provider)) return "被动定位";
        if ("fused".equals(provider)) return "融合定位";
        return provider == null ? "不可用" : provider;
    }

    public static boolean isValidProvider(String provider) {
        return "gps".equals(provider) || "network".equals(provider)
                || "fused".equals(provider) || "passive".equals(provider);
    }

    public String permissionLabel() {
        if (fineGranted) return "精确位置（已授权）";
        if (permissionGranted) return "大致位置（已授权）";
        return "未授权";
    }

    public String coordinateText() {
        if (!hasLocation) return "暂无";
        return String.format(Locale.ROOT, "%.6f, %.6f", latitude, longitude);
    }
}
