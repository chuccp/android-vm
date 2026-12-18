package android.location;

import android.app.PendingIntent;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.Executor;
import java.util.function.Consumer;

/**
 * Guest 侧 android.location.LocationManager（AOSP 公开面）。
 *
 * <p>能力边界（如实暴露，不伪造）：VM 没有定位后端——不存在任何 provider。
 * 因此：
 * <ul>
 *   <li>{@link #getAllProviders()} / {@code getProviders(...)} 恒返回空列表；</li>
 *   <li>{@link #hasProvider(String)} / {@link #isProviderEnabled(String)} /
 *       {@link #isLocationEnabled()} 恒为 false；</li>
 *   <li>{@link #getLastKnownLocation(String)} / {@link #getProvider(String)} /
 *       {@link #getBestProvider(Criteria, boolean)} 恒为 null；</li>
 *   <li>注册/反注册类方法为 no-op（无 provider 可注册），监听器不会被回调。</li>
 * </ul>
 * 需要定位数据的调用方按 AOSP 语义自行处理「无 provider / 无结果」。
 */
public class LocationManager {

    public static final String GPS_PROVIDER = "gps";
    public static final String NETWORK_PROVIDER = "network";
    public static final String PASSIVE_PROVIDER = "passive";
    public static final String FUSED_PROVIDER = "fused";

    public static final String KEY_PROVIDER_ENABLED = "providerEnabled";
    public static final String KEY_STATUS_CHANGED = "statusChanged";
    public static final String KEY_LOCATION_CHANGED = "locationChanged";

    public static final int OUT_OF_SERVICE = 0;
    public static final int TEMPORARILY_UNAVAILABLE = 1;
    public static final int AVAILABLE = 2;

    private static final LocationManager INSTANCE = new LocationManager();

    /**
     * AOSP 无公开构造器（实例经 Context.getSystemService 取得）。此处保留一个
     * 公开无参构造器以满足部分依赖直接 new 的调用面；语义与系统实例一致。
     */
    public LocationManager() {
    }

    public static LocationManager getInstance() {
        return INSTANCE;
    }

    // ---- provider 查询面 ----

    public List<String> getAllProviders() {
        return new ArrayList<String>();
    }

    public List<String> getProviders(boolean enabledOnly) {
        return new ArrayList<String>();
    }

    public List<String> getProviders(Criteria criteria, boolean enabledOnly) {
        return new ArrayList<String>();
    }

    public String getBestProvider(Criteria criteria, boolean enabledOnly) {
        return null;
    }

    public LocationProvider getProvider(String name) {
        return null;
    }

    public boolean hasProvider(String provider) {
        return false;
    }

    public boolean isProviderEnabled(String provider) {
        return false;
    }

    public boolean isLocationEnabled() {
        return false;
    }

    public Location getLastKnownLocation(String provider) {
        return null;
    }

    // ---- 位置更新注册面（无 provider，恒 no-op）----

    public void requestLocationUpdates(String provider, long minTimeMs, float minDistanceM,
                                       LocationListener listener) {
    }

    public void requestLocationUpdates(String provider, long minTimeMs, float minDistanceM,
                                       LocationListener listener, Looper looper) {
    }

    public void requestLocationUpdates(long minTimeMs, float minDistanceM, Criteria criteria,
                                       LocationListener listener, Looper looper) {
    }

    public void requestLocationUpdates(String provider, long minTimeMs, float minDistanceM,
                                       PendingIntent pendingIntent) {
    }

    public void requestLocationUpdates(long minTimeMs, float minDistanceM, Criteria criteria,
                                       PendingIntent pendingIntent) {
    }

    public void requestLocationUpdates(String provider, LocationRequest request,
                                       Executor executor, LocationListener listener) {
    }

    public void requestSingleUpdate(String provider, LocationListener listener, Looper looper) {
    }

    public void requestSingleUpdate(Criteria criteria, LocationListener listener, Looper looper) {
    }

    public void requestSingleUpdate(String provider, PendingIntent pendingIntent) {
    }

    public void requestSingleUpdate(Criteria criteria, PendingIntent pendingIntent) {
    }

    public void removeUpdates(LocationListener listener) {
    }

    public void removeUpdates(PendingIntent pendingIntent) {
    }

    public void getCurrentLocation(String provider, CancellationSignal cancellationSignal,
                                   Executor executor, Consumer<Location> consumer) {
    }

    // ---- GPS / NMEA / GNSS 监听面（无后端，恒不注册成功）----

    public boolean addGpsStatusListener(GpsStatus.Listener listener) {
        return false;
    }

    public void removeGpsStatusListener(GpsStatus.Listener listener) {
    }

    public boolean addNmeaListener(GpsStatus.NmeaListener listener) {
        return false;
    }

    public void removeNmeaListener(GpsStatus.NmeaListener listener) {
    }

    public boolean addNmeaListener(OnNmeaMessageListener listener) {
        return false;
    }

    public void removeNmeaListener(OnNmeaMessageListener listener) {
    }

    public GpsStatus getGpsStatus(GpsStatus status) {
        return null;
    }

    public boolean registerGnssStatusCallback(GnssStatus.Callback callback) {
        return false;
    }

    public boolean registerGnssStatusCallback(GnssStatus.Callback callback, Handler handler) {
        return false;
    }

    public boolean registerGnssStatusCallback(Executor executor, GnssStatus.Callback callback) {
        return false;
    }

    public void unregisterGnssStatusCallback(GnssStatus.Callback callback) {
    }

    public boolean registerGnssMeasurementsCallback(GnssMeasurementsEvent.Callback callback,
                                                    Handler handler) {
        return false;
    }

    public boolean registerGnssMeasurementsCallback(Executor executor,
                                                    GnssMeasurementsEvent.Callback callback) {
        return false;
    }

    public void unregisterGnssMeasurementsCallback(GnssMeasurementsEvent.Callback callback) {
    }

    public boolean registerGnssNavigationMessageCallback(
            GnssNavigationMessage.Callback callback) {
        return false;
    }

    public void unregisterGnssNavigationMessageCallback(
            GnssNavigationMessage.Callback callback) {
    }

    public String getGnssHardwareModelName() {
        return null;
    }

    public int getGnssYearOfHardware() {
        return 0;
    }

    // ---- 邻近告警 / 测试 provider / 扩展命令（无后端）----

    public void addProximityAlert(double latitude, double longitude, float radius,
                                  long expiration, PendingIntent intent) {
    }

    public void removeProximityAlert(PendingIntent intent) {
    }

    public void addTestProvider(String name, boolean requiresNetwork, boolean requiresSatellite,
                                boolean requiresCell, boolean hasMonetaryCost,
                                boolean supportsAltitude, boolean supportsSpeed,
                                boolean supportsBearing, int powerRequirement, int accuracy) {
    }

    public void removeTestProvider(String provider) {
    }

    public void setTestProviderEnabled(String provider, boolean enabled) {
    }

    public void clearTestProviderEnabled(String provider) {
    }

    public void setTestProviderLocation(String provider, Location location) {
    }

    public void clearTestProviderLocation(String provider) {
    }

    public void setTestProviderStatus(String provider, int status, Bundle extras, long updateTime) {
    }

    public void clearTestProviderStatus(String provider) {
    }

    public boolean sendExtraCommand(String provider, String command, Bundle extras) {
        return false;
    }
}
