package android.telephony;

/** Guest side android.telephony.TelephonyManager (generic VM projection). */
public class TelephonyManager {
    public static final int PHONE_TYPE_NONE = 0;
    public static final int PHONE_TYPE_GSM = 1;
    public static final int PHONE_TYPE_CDMA = 2;
    public static final int PHONE_TYPE_SIP = 3;

    public static final int SIM_STATE_UNKNOWN = 0;
    public static final int SIM_STATE_ABSENT = 1;
    public static final int SIM_STATE_PIN_REQUIRED = 2;
    public static final int SIM_STATE_PUK_REQUIRED = 3;
    public static final int SIM_STATE_NETWORK_LOCKED = 4;
    public static final int SIM_STATE_READY = 5;
    public static final int SIM_STATE_NOT_READY = 6;
    public static final int SIM_STATE_PERM_DISABLED = 7;
    public static final int SIM_STATE_CARD_IO_ERROR = 8;
    public static final int SIM_STATE_CARD_RESTRICTED = 9;

    public static final int NETWORK_TYPE_UNKNOWN = 0;
    public static final int NETWORK_TYPE_GPRS = 1;
    public static final int NETWORK_TYPE_EDGE = 2;
    public static final int NETWORK_TYPE_UMTS = 3;
    public static final int NETWORK_TYPE_CDMA = 4;
    public static final int NETWORK_TYPE_EVDO_0 = 5;
    public static final int NETWORK_TYPE_EVDO_A = 6;
    public static final int NETWORK_TYPE_1xRTT = 7;
    public static final int NETWORK_TYPE_HSDPA = 8;
    public static final int NETWORK_TYPE_HSUPA = 9;
    public static final int NETWORK_TYPE_HSPA = 10;
    public static final int NETWORK_TYPE_IDEN = 11;
    public static final int NETWORK_TYPE_EVDO_B = 12;
    public static final int NETWORK_TYPE_LTE = 13;
    public static final int NETWORK_TYPE_EHRPD = 14;
    public static final int NETWORK_TYPE_HSPAP = 15;
    public static final int NETWORK_TYPE_GSM = 16;
    public static final int NETWORK_TYPE_TD_SCDMA = 17;
    public static final int NETWORK_TYPE_IWLAN = 18;
    public static final int NETWORK_TYPE_NR = 20;

    public static final int DATA_DISCONNECTED = 0;
    public static final int DATA_CONNECTING = 1;
    public static final int DATA_CONNECTED = 2;
    public static final int DATA_SUSPENDED = 3;
    public static final int DATA_DISCONNECTING = 4;

    public static final int CALL_STATE_IDLE = 0;
    public static final int CALL_STATE_RINGING = 1;
    public static final int CALL_STATE_OFFHOOK = 2;

    public static final String ACTION_PHONE_STATE_CHANGED = "android.intent.action.PHONE_STATE";
    public static final String EXTRA_STATE = "state";
    public static final String EXTRA_INCOMING_NUMBER = "incoming_number";

    public TelephonyManager() {
    }

    public TelephonyManager(android.content.Context context) {
    }

    public String getDeviceId() { return null; }
    public String getDeviceId(int slotIndex) { return null; }
    public String getImei() { return null; }
    public String getImei(int slotIndex) { return null; }
    public String getMeid() { return null; }
    public String getMeid(int slotIndex) { return null; }
    public String getSubscriberId() { return null; }
    public String getSubscriberId(int slotIndex) { return null; }
    public String getSimSerialNumber() { return null; }
    public String getSimSerialNumber(int slotIndex) { return null; }
    public String getLine1Number() { return null; }
    public String getLine1Number(int slotIndex) { return null; }
    public String getVoiceMailNumber() { return null; }
    public String getNetworkOperator() { return ""; }
    public String getNetworkOperatorName() { return ""; }
    public String getSimOperator() { return ""; }
    public String getSimOperatorName() { return ""; }
    public String getSimCountryIso() { return ""; }
    public String getNetworkCountryIso() { return ""; }
    public int getSimState() { return SIM_STATE_READY; }
    public int getSimState(int slotIndex) { return SIM_STATE_READY; }
    public int getPhoneType() { return PHONE_TYPE_NONE; }
    public int getNetworkType() { return NETWORK_TYPE_UNKNOWN; }
    public int getDataState() { return DATA_DISCONNECTED; }
    public int getCallState() { return CALL_STATE_IDLE; }
    public boolean isDataEnabled() { return false; }
    public boolean isDataEnabled(int subscriptionId) { return false; }
    public boolean isNetworkRoaming() { return false; }
    public boolean hasIccCard() { return false; }
    public int getSimCount() { return 1; }
    public static int getDefaultDataSubscriptionId() { return 0; }
    public static int getDefaultVoiceSubscriptionId() { return 0; }
    public static int getDefaultSmsSubscriptionId() { return 0; }
    public java.util.List<android.telephony.SubscriptionInfo> getActiveSubscriptionInfoList() {
        return null;
    }
    public android.telephony.SubscriptionInfo getActiveSubscriptionInfo(int subscriptionId) {
        return null;
    }
}
