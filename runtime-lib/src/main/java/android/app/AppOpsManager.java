package android.app;

/**
 * Guest 侧 android.app.AppOpsManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AppOpsManager {

    public static final int MODE_ALLOWED = 0;
    public static final int MODE_DEFAULT = 3;
    public static final int MODE_ERRORED = 2;
    public static final int MODE_FOREGROUND = 4;
    public static final int MODE_IGNORED = 1;
    public static final java.lang.String OPSTR_ADD_VOICEMAIL = "android:add_voicemail";
    public static final java.lang.String OPSTR_ANSWER_PHONE_CALLS = "android:answer_phone_calls";
    public static final java.lang.String OPSTR_BODY_SENSORS = "android:body_sensors";
    public static final java.lang.String OPSTR_CALL_PHONE = "android:call_phone";
    public static final java.lang.String OPSTR_CAMERA = "android:camera";
    public static final java.lang.String OPSTR_COARSE_LOCATION = "android:coarse_location";
    public static final java.lang.String OPSTR_FINE_LOCATION = "android:fine_location";
    public static final java.lang.String OPSTR_GET_USAGE_STATS = "android:get_usage_stats";
    public static final java.lang.String OPSTR_MOCK_LOCATION = "android:mock_location";
    public static final java.lang.String OPSTR_MONITOR_HIGH_POWER_LOCATION = "android:monitor_location_high_power";
    public static final java.lang.String OPSTR_MONITOR_LOCATION = "android:monitor_location";
    public static final java.lang.String OPSTR_PICTURE_IN_PICTURE = "android:picture_in_picture";
    public static final java.lang.String OPSTR_PROCESS_OUTGOING_CALLS = "android:process_outgoing_calls";
    public static final java.lang.String OPSTR_READ_CALENDAR = "android:read_calendar";
    public static final java.lang.String OPSTR_READ_CALL_LOG = "android:read_call_log";
    public static final java.lang.String OPSTR_READ_CELL_BROADCASTS = "android:read_cell_broadcasts";
    public static final java.lang.String OPSTR_READ_CONTACTS = "android:read_contacts";
    public static final java.lang.String OPSTR_READ_EXTERNAL_STORAGE = "android:read_external_storage";
    public static final java.lang.String OPSTR_READ_PHONE_NUMBERS = "android:read_phone_numbers";
    public static final java.lang.String OPSTR_READ_PHONE_STATE = "android:read_phone_state";
    public static final java.lang.String OPSTR_READ_SMS = "android:read_sms";
    public static final java.lang.String OPSTR_RECEIVE_MMS = "android:receive_mms";
    public static final java.lang.String OPSTR_RECEIVE_SMS = "android:receive_sms";
    public static final java.lang.String OPSTR_RECEIVE_WAP_PUSH = "android:receive_wap_push";
    public static final java.lang.String OPSTR_RECORD_AUDIO = "android:record_audio";
    public static final java.lang.String OPSTR_SEND_SMS = "android:send_sms";
    public static final java.lang.String OPSTR_SYSTEM_ALERT_WINDOW = "android:system_alert_window";
    public static final java.lang.String OPSTR_USE_FINGERPRINT = "android:use_fingerprint";
    public static final java.lang.String OPSTR_USE_SIP = "android:use_sip";
    public static final java.lang.String OPSTR_WRITE_CALENDAR = "android:write_calendar";
    public static final java.lang.String OPSTR_WRITE_CALL_LOG = "android:write_call_log";
    public static final java.lang.String OPSTR_WRITE_CONTACTS = "android:write_contacts";
    public static final java.lang.String OPSTR_WRITE_EXTERNAL_STORAGE = "android:write_external_storage";
    public static final java.lang.String OPSTR_WRITE_SETTINGS = "android:write_settings";
    public static final int WATCH_FOREGROUND_CHANGES = 1;

    public AppOpsManager() {
    }

    public static java.lang.String permissionToOp(java.lang.String a0) {
        return null;
    }

    public void startWatchingMode(java.lang.String a0, java.lang.String a1, android.app.AppOpsManager.OnOpChangedListener a2) {
    }

    public void startWatchingMode(java.lang.String a0, java.lang.String a1, int a2, android.app.AppOpsManager.OnOpChangedListener a3) {
    }

    public void stopWatchingMode(android.app.AppOpsManager.OnOpChangedListener a0) {
    }

    public void startWatchingActive(java.lang.String[] a0, java.util.concurrent.Executor a1, android.app.AppOpsManager.OnOpActiveChangedListener a2) {
    }

    public void stopWatchingActive(android.app.AppOpsManager.OnOpActiveChangedListener a0) {
    }

    public int unsafeCheckOp(java.lang.String a0, int a1, java.lang.String a2) {
        return 0;
    }

    public int checkOp(java.lang.String a0, int a1, java.lang.String a2) {
        return 0;
    }

    public int unsafeCheckOpNoThrow(java.lang.String a0, int a1, java.lang.String a2) {
        return 0;
    }

    public int checkOpNoThrow(java.lang.String a0, int a1, java.lang.String a2) {
        return 0;
    }

    public int unsafeCheckOpRaw(java.lang.String a0, int a1, java.lang.String a2) {
        return 0;
    }

    public int unsafeCheckOpRawNoThrow(java.lang.String a0, int a1, java.lang.String a2) {
        return 0;
    }

    public int noteOp(java.lang.String a0, int a1, java.lang.String a2) {
        return 0;
    }

    public int noteOp(java.lang.String a0, int a1, java.lang.String a2, java.lang.String a3, java.lang.String a4) {
        return 0;
    }

    public int noteOpNoThrow(java.lang.String a0, int a1, java.lang.String a2) {
        return 0;
    }

    public int noteOpNoThrow(java.lang.String a0, int a1, java.lang.String a2, java.lang.String a3, java.lang.String a4) {
        return 0;
    }

    public int noteProxyOp(java.lang.String a0, java.lang.String a1) {
        return 0;
    }

    public int noteProxyOp(java.lang.String a0, java.lang.String a1, int a2, java.lang.String a3, java.lang.String a4) {
        return 0;
    }

    public int noteProxyOpNoThrow(java.lang.String a0, java.lang.String a1) {
        return 0;
    }

    public int noteProxyOpNoThrow(java.lang.String a0, java.lang.String a1, int a2) {
        return 0;
    }

    public int noteProxyOpNoThrow(java.lang.String a0, java.lang.String a1, int a2, java.lang.String a3, java.lang.String a4) {
        return 0;
    }

    public void checkPackage(int a0, java.lang.String a1) {
    }

    public int startOp(java.lang.String a0, int a1, java.lang.String a2) {
        return 0;
    }

    public int startOp(java.lang.String a0, int a1, java.lang.String a2, java.lang.String a3, java.lang.String a4) {
        return 0;
    }

    public int startOpNoThrow(java.lang.String a0, int a1, java.lang.String a2) {
        return 0;
    }

    public int startOpNoThrow(java.lang.String a0, int a1, java.lang.String a2, java.lang.String a3, java.lang.String a4) {
        return 0;
    }

    public int startProxyOp(java.lang.String a0, int a1, java.lang.String a2, java.lang.String a3, java.lang.String a4) {
        return 0;
    }

    public int startProxyOpNoThrow(java.lang.String a0, int a1, java.lang.String a2, java.lang.String a3, java.lang.String a4) {
        return 0;
    }

    public void finishOp(java.lang.String a0, int a1, java.lang.String a2) {
    }

    public void finishOp(java.lang.String a0, int a1, java.lang.String a2, java.lang.String a3) {
    }

    public void finishProxyOp(java.lang.String a0, int a1, java.lang.String a2, java.lang.String a3) {
    }

    public boolean isOpActive(java.lang.String a0, int a1, java.lang.String a2) {
        return false;
    }

    public void setOnOpNotedCallback(java.util.concurrent.Executor a0, android.app.AppOpsManager.OnOpNotedCallback a1) {
    }

    public interface OnOpActiveChangedListener {

        default void onOpActiveChanged(java.lang.String a0, int a1, java.lang.String a2, boolean a3) {
        }

        default void onOpActiveChanged(java.lang.String a0, int a1, java.lang.String a2, java.lang.String a3, int a4, boolean a5, int a6, int a7) {
        }
    }

    public interface OnOpChangedListener {

        default void onOpChanged(java.lang.String a0, java.lang.String a1) {
        }

        default void onOpChanged(java.lang.String a0, java.lang.String a1, int a2, java.lang.String a3) {
        }
    }

    public class OnOpNotedCallback {

        public OnOpNotedCallback() {
        }

        public void onNoted(android.app.SyncNotedAppOp a0) {
        }

        public void onSelfNoted(android.app.SyncNotedAppOp a0) {
        }

        public void onAsyncNoted(android.app.AsyncNotedAppOp a0) {
        }
    }
}
