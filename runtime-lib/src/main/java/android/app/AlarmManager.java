package android.app;

/**
 * Guest 侧 android.app.AlarmManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AlarmManager {

    public static final java.lang.String ACTION_NEXT_ALARM_CLOCK_CHANGED = "android.app.action.NEXT_ALARM_CLOCK_CHANGED";
    public static final java.lang.String ACTION_SCHEDULE_EXACT_ALARM_PERMISSION_STATE_CHANGED = "android.app.action.SCHEDULE_EXACT_ALARM_PERMISSION_STATE_CHANGED";
    public static final int ELAPSED_REALTIME = 3;
    public static final int ELAPSED_REALTIME_WAKEUP = 2;
    public static final long INTERVAL_DAY = 86400000L;
    public static final long INTERVAL_FIFTEEN_MINUTES = 900000L;
    public static final long INTERVAL_HALF_DAY = 43200000L;
    public static final long INTERVAL_HALF_HOUR = 1800000L;
    public static final long INTERVAL_HOUR = 3600000L;
    public static final int RTC = 1;
    public static final int RTC_WAKEUP = 0;

    public AlarmManager() {
    }

    public void set(int a0, long a1, android.app.PendingIntent a2) {
    }

    public void set(int a0, long a1, java.lang.String a2, android.app.AlarmManager.OnAlarmListener a3, android.os.Handler a4) {
    }

    public void setRepeating(int a0, long a1, long a2, android.app.PendingIntent a3) {
    }

    public void setWindow(int a0, long a1, long a2, android.app.PendingIntent a3) {
    }

    public void setWindow(int a0, long a1, long a2, java.lang.String a3, android.app.AlarmManager.OnAlarmListener a4, android.os.Handler a5) {
    }

    public void setWindow(int a0, long a1, long a2, java.lang.String a3, java.util.concurrent.Executor a4, android.app.AlarmManager.OnAlarmListener a5) {
    }

    public void setExact(int a0, long a1, android.app.PendingIntent a2) {
    }

    public void setExact(int a0, long a1, java.lang.String a2, android.app.AlarmManager.OnAlarmListener a3, android.os.Handler a4) {
    }

    public void setAlarmClock(android.app.AlarmManager.AlarmClockInfo a0, android.app.PendingIntent a1) {
    }

    public void setInexactRepeating(int a0, long a1, long a2, android.app.PendingIntent a3) {
    }

    public void setAndAllowWhileIdle(int a0, long a1, android.app.PendingIntent a2) {
    }

    public void setExactAndAllowWhileIdle(int a0, long a1, android.app.PendingIntent a2) {
    }

    public void cancel(android.app.PendingIntent a0) {
    }

    public void cancel(android.app.AlarmManager.OnAlarmListener a0) {
    }

    public void cancelAll() {
    }

    public void setTime(long a0) {
    }

    public void setTimeZone(java.lang.String a0) {
    }

    public boolean canScheduleExactAlarms() {
        return false;
    }

    public android.app.AlarmManager.AlarmClockInfo getNextAlarmClock() {
        return null;
    }

    public final class AlarmClockInfo implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public AlarmClockInfo() {
        }

        public AlarmClockInfo(long a0, android.app.PendingIntent a1) {
        }

        public long getTriggerTime() {
            return 0L;
        }

        public android.app.PendingIntent getShowIntent() {
            return null;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }
    }

    public interface OnAlarmListener {

        default void onAlarm() {
        }
    }
}
