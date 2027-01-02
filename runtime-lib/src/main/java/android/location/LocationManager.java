package android.location;

import android.app.PendingIntent;
import android.content.VmContext;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.Executor;
import java.util.function.Consumer;

/**
 * Guest 侧 android.location.LocationManager。
 *
 * <p>定位数据由宿主设置页经 hostbridge 的 location.* 快照下发：
 * 定位服务开关、provider、经纬度、海拔、精度与时间。未下发或关闭时按
 * AOSP 语义返回无 provider / null。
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
    /** AOSP 隐藏字段：部分系统库通过 JNI 读取。 */
    private ILocationManager mService;

    private final Map<LocationListener, Runnable> mUpdates = new HashMap<>();
    private final Map<OnNmeaMessageListener, Handler> mNmeaListeners = new HashMap<>();

    public LocationManager() {
    }

    public static LocationManager getInstance() {
        return INSTANCE;
    }

    private static String configuredProvider() {
        String provider = VmContext.locationProvider();
        if (provider == null || provider.isEmpty()) return GPS_PROVIDER;
        return provider;
    }

    private static boolean isKnownProvider(String provider) {
        return GPS_PROVIDER.equals(provider) || NETWORK_PROVIDER.equals(provider)
                || PASSIVE_PROVIDER.equals(provider) || FUSED_PROVIDER.equals(provider);
    }

    private static Location currentLocation(String requestedProvider) {
        if (!VmContext.locationEnabled() || !VmContext.locationHasFix()) return null;
        String provider = configuredProvider();
        // 宿主快照里的 provider 只表示宿主拿到的定位来源（可能是 fused/gps/network），
        // 不代表 guest 只能向同名 provider 请求。真实 Android 上 gps/network/passive
        // 都能返回最近一次定位；应用（尤其只用 LocationManager 而不用 GMS 的应用）
        // 常向 "gps" 或 "network" 注册，这里按 AOSP 语义对所有已知 provider 都返回
        // 同一份最近定位，provider 名称保持调用方请求名，避免应用误判 provider 不可用。
        String outProvider = isKnownProvider(requestedProvider) ? requestedProvider : provider;
        Location location = new Location(outProvider);
        location.setLatitude(VmContext.locationLatitude());
        location.setLongitude(VmContext.locationLongitude());
        location.setAltitude(VmContext.locationAltitude());
        float accuracy = (float) VmContext.locationAccuracy();
        if (!(accuracy > 0f) || Float.isNaN(accuracy) || accuracy > 10000f) accuracy = 10f;
        location.setAccuracy(accuracy);
        long now = System.currentTimeMillis();
        long time = VmContext.locationTime();
        // 宿主的 lastKnownLocation 可能来自很早的模拟定位或缓存，时间戳可能过旧/偏差。
        // VM 的快照在定位开启且有效期间视为“当前有效定位”，过旧或未来的时间戳按当前
        // 时间刷新，避免应用（尤其路线规划/导航）因陈旧时间判定为“获取最新位置失败”。
        if (time <= 0L || time > now + 60000L || now - time > 60000L) time = now;
        location.setTime(time);
        location.setElapsedRealtimeNanos(SystemClock.elapsedRealtimeNanos());
        return location;
    }

    private void scheduleUpdates(final String provider, final long minTimeMs,
                                 final LocationListener listener, Looper looper) {
        if (listener == null) return;
        final Looper target = looper != null ? looper : Looper.getMainLooper();
        final Handler handler = new Handler(target);
        final Runnable[] task = new Runnable[1];
        task[0] = new Runnable() {
            @Override
            public void run() {
                Location location = currentLocation(provider);
                if (location != null) listener.onLocationChanged(location);
                if (minTimeMs > 0 && mUpdates.get(listener) == task[0]) {
                    handler.postDelayed(task[0], Math.max(minTimeMs, 1000L));
                }
            }
        };
        mUpdates.put(listener, task[0]);
        handler.post(task[0]);
    }

    private void deliverOnce(final String provider, final LocationListener listener, Looper looper) {
        if (listener == null) return;
        final Looper target = looper != null ? looper : Looper.getMainLooper();
        final Handler handler = new Handler(target);
        handler.post(new Runnable() {
            @Override
            public void run() {
                Location location = currentLocation(provider);
                if (location != null) listener.onLocationChanged(location);
            }
        });
    }

    // ---- provider 查询面 ----

    public List<String> getAllProviders() {
        List<String> providers = new ArrayList<>();
        providers.add(FUSED_PROVIDER);
        providers.add(GPS_PROVIDER);
        providers.add(NETWORK_PROVIDER);
        providers.add(PASSIVE_PROVIDER);
        return providers;
    }

    public List<String> getProviders(boolean enabledOnly) {
        if (enabledOnly && !VmContext.locationEnabled()) {
            return new ArrayList<>();
        }
        return getAllProviders();
    }

    public List<String> getProviders(Criteria criteria, boolean enabledOnly) {
        return getProviders(enabledOnly);
    }

    public String getBestProvider(Criteria criteria, boolean enabledOnly) {
        if (enabledOnly && !VmContext.locationEnabled()) return null;
        return GPS_PROVIDER;
    }

    public LocationProvider getProvider(String name) {
        if (!isKnownProvider(name)) return null;
        return new LocationProvider(name);
    }

    public boolean hasProvider(String provider) {
        return isKnownProvider(provider);
    }

    public boolean isProviderEnabled(String provider) {
        return VmContext.locationEnabled() && isKnownProvider(provider);
    }

    public boolean isLocationEnabled() {
        return VmContext.locationEnabled();
    }

    /** AOSP 定位 facade：返回当前 provider 的最近一次有效定位。 */
    public Location getLastLocation() {
        return getLastKnownLocation(configuredProvider());
    }

    public Location getLastKnownLocation(String provider) {
        return currentLocation(provider);
    }

    // ---- 位置更新注册面 ----

    public void requestLocationUpdates(String provider, long minTimeMs, float minDistanceM,
                                       LocationListener listener) {
        scheduleUpdates(provider, minTimeMs, listener, null);
    }

    public void requestLocationUpdates(String provider, long minTimeMs, float minDistanceM,
                                       LocationListener listener, Looper looper) {
        scheduleUpdates(provider, minTimeMs, listener, looper);
    }

    public void requestLocationUpdates(long minTimeMs, float minDistanceM, Criteria criteria,
                                       LocationListener listener, Looper looper) {
        scheduleUpdates(configuredProvider(), minTimeMs, listener, looper);
    }

    public void requestLocationUpdates(String provider, long minTimeMs, float minDistanceM,
                                       PendingIntent pendingIntent) {
    }

    public void requestLocationUpdates(long minTimeMs, float minDistanceM, Criteria criteria,
                                       PendingIntent pendingIntent) {
    }

    public void requestLocationUpdates(String provider, LocationRequest request,
                                       Executor executor, LocationListener listener) {
        scheduleUpdates(provider, 1000L, listener, null);
    }

    public void requestSingleUpdate(String provider, LocationListener listener, Looper looper) {
        deliverOnce(provider, listener, looper);
    }

    public void requestSingleUpdate(Criteria criteria, LocationListener listener, Looper looper) {
        deliverOnce(configuredProvider(), listener, looper);
    }

    public void requestSingleUpdate(String provider, PendingIntent pendingIntent) {
    }

    public void requestSingleUpdate(Criteria criteria, PendingIntent pendingIntent) {
    }

    public void removeUpdates(LocationListener listener) {
        if (listener == null) return;
        mUpdates.remove(listener);
    }

    public void removeUpdates(PendingIntent pendingIntent) {
    }

    public void getCurrentLocation(String provider, CancellationSignal cancellationSignal,
                                   final Executor executor, final Consumer<Location> consumer) {
        if (executor == null || consumer == null) return;
        executor.execute(new Runnable() {
            @Override
            public void run() {
                consumer.accept(currentLocation(provider));
            }
        });
    }

    // ---- GPS / NMEA / GNSS 监听面 ----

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
        return addNmeaListener(listener, null);
    }

    public boolean addNmeaListener(OnNmeaMessageListener listener, Handler handler) {
        if (listener == null) return false;
        mNmeaListeners.put(listener, handler);
        return false;
    }

    public void removeNmeaListener(OnNmeaMessageListener listener) {
        if (listener != null) mNmeaListeners.remove(listener);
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

    public boolean registerGnssNavigationMessageCallback(
            GnssNavigationMessage.Callback callback, Handler handler) {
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

    // ---- 邻近告警 / 测试 provider / 扩展命令 ----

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
