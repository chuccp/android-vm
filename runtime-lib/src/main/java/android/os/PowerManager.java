package android.os;

/**
 * Guest 侧 android.os.PowerManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class PowerManager {

    public static final int ACQUIRE_CAUSES_WAKEUP = 268435456;
    public static final java.lang.String ACTION_DEVICE_IDLE_MODE_CHANGED = "android.os.action.DEVICE_IDLE_MODE_CHANGED";
    public static final java.lang.String ACTION_DEVICE_LIGHT_IDLE_MODE_CHANGED = "android.os.action.LIGHT_DEVICE_IDLE_MODE_CHANGED";
    public static final java.lang.String ACTION_LOW_POWER_STANDBY_ENABLED_CHANGED = "android.os.action.LOW_POWER_STANDBY_ENABLED_CHANGED";
    public static final java.lang.String ACTION_LOW_POWER_STANDBY_POLICY_CHANGED = "android.os.action.LOW_POWER_STANDBY_POLICY_CHANGED";
    public static final java.lang.String ACTION_POWER_SAVE_MODE_CHANGED = "android.os.action.POWER_SAVE_MODE_CHANGED";
    public static final java.lang.String FEATURE_WAKE_ON_LAN_IN_LOW_POWER_STANDBY = "com.android.lowpowerstandby.WAKE_ON_LAN";
    public static final int FULL_WAKE_LOCK = 26;
    public static final int LOCATION_MODE_ALL_DISABLED_WHEN_SCREEN_OFF = 2;
    public static final int LOCATION_MODE_FOREGROUND_ONLY = 3;
    public static final int LOCATION_MODE_GPS_DISABLED_WHEN_SCREEN_OFF = 1;
    public static final int LOCATION_MODE_NO_CHANGE = 0;
    public static final int LOCATION_MODE_THROTTLE_REQUESTS_WHEN_SCREEN_OFF = 4;
    public static final int LOW_POWER_STANDBY_ALLOWED_REASON_ONGOING_CALL = 4;
    public static final int LOW_POWER_STANDBY_ALLOWED_REASON_TEMP_POWER_SAVE_ALLOWLIST = 2;
    public static final int LOW_POWER_STANDBY_ALLOWED_REASON_VOICE_INTERACTION = 1;
    public static final int ON_AFTER_RELEASE = 536870912;
    public static final int PARTIAL_WAKE_LOCK = 1;
    public static final int PROXIMITY_SCREEN_OFF_WAKE_LOCK = 32;
    public static final int RELEASE_FLAG_WAIT_FOR_NO_PROXIMITY = 1;
    public static final int SCREEN_BRIGHT_WAKE_LOCK = 10;
    public static final int SCREEN_DIM_WAKE_LOCK = 6;
    public static final int THERMAL_STATUS_CRITICAL = 4;
    public static final int THERMAL_STATUS_EMERGENCY = 5;
    public static final int THERMAL_STATUS_LIGHT = 1;
    public static final int THERMAL_STATUS_MODERATE = 2;
    public static final int THERMAL_STATUS_NONE = 0;
    public static final int THERMAL_STATUS_SEVERE = 3;
    public static final int THERMAL_STATUS_SHUTDOWN = 6;

    public PowerManager() {
    }

    public android.os.PowerManager.WakeLock newWakeLock(int a0, java.lang.String a1) {
        return new WakeLock(this);
    }

    public boolean isWakeLockLevelSupported(int a0) {
        return false;
    }

    public boolean isScreenOn() {
        return true;
    }

    public boolean isInteractive() {
        return true;
    }

    public boolean isRebootingUserspaceSupported() {
        return false;
    }

    public void reboot(java.lang.String a0) {
    }

    public boolean isPowerSaveMode() {
        return false;
    }

    public java.time.Duration getBatteryDischargePrediction() {
        return null;
    }

    public boolean isBatteryDischargePredictionPersonalized() {
        return false;
    }

    public int getLocationPowerSaveMode() {
        return 0;
    }

    public boolean isDeviceIdleMode() {
        return false;
    }

    public boolean isDeviceLightIdleMode() {
        return false;
    }

    public boolean isLowPowerStandbyEnabled() {
        return false;
    }

    public boolean isExemptFromLowPowerStandby() {
        return false;
    }

    public boolean isAllowedInLowPowerStandby(int a0) {
        return false;
    }

    public boolean isAllowedInLowPowerStandby(java.lang.String a0) {
        return false;
    }

    public boolean isIgnoringBatteryOptimizations(java.lang.String a0) {
        return true;
    }

    public boolean isSustainedPerformanceModeSupported() {
        return false;
    }

    public int getCurrentThermalStatus() {
        return 0;
    }

    public void addThermalStatusListener(android.os.PowerManager.OnThermalStatusChangedListener a0) {
    }

    public void addThermalStatusListener(java.util.concurrent.Executor a0, android.os.PowerManager.OnThermalStatusChangedListener a1) {
    }

    public void removeThermalStatusListener(android.os.PowerManager.OnThermalStatusChangedListener a0) {
    }

    public float getThermalHeadroom(int a0) {
        return 0.0f;
    }

    public java.util.Map getThermalHeadroomThresholds() {
        return null;
    }

    public interface OnThermalStatusChangedListener {

        default void onThermalStatusChanged(int a0) {
        }
    }

    public final class WakeLock {
        private boolean referenceCounted;
        private int count;
        private boolean held;

        public WakeLock() {
        }

        public WakeLock(android.os.PowerManager a0) {
        }

        public void finalize() {
        }

        public void setReferenceCounted(boolean a0) {
            referenceCounted = a0;
        }

        public synchronized void acquire() {
            if (referenceCounted) {
                count++;
            } else if (held) {
                throw new RuntimeException("WakeLock already held");
            }
            held = true;
        }

        public void acquire(long a0) {
            acquire();
        }

        public synchronized void release() {
            if (count > 0) {
                count--;
            }
            held = count > 0;
        }

        public void release(int a0) {
            release();
        }

        public boolean isHeld() {
            return held;
        }

        public void setWorkSource(android.os.WorkSource a0) {
        }

        public java.lang.String toString() {
            return "WakeLock{held=" + held + "}";
        }

        public void setStateListener(java.util.concurrent.Executor a0, android.os.PowerManager.WakeLockStateListener a1) {
        }
    }

    public interface WakeLockStateListener {

        default void onStateChanged(boolean a0) {
        }
    }
}
