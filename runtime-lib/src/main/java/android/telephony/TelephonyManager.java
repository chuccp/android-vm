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

    private static final String PERMISSION_READ_PHONE_STATE =
            "android.permission.READ_PHONE_STATE";
    private static final String PERMISSION_READ_PHONE_NUMBERS =
            "android.permission.READ_PHONE_NUMBERS";
    private static final String PERMISSION_READ_SMS =
            "android.permission.READ_SMS";
    private static final String PERMISSION_READ_PRIVILEGED_PHONE_STATE =
            "android.permission.READ_PRIVILEGED_PHONE_STATE";
    private static final int PERMISSION_GRANTED = 0;  // PackageManager.PERMISSION_GRANTED
    private static final int ANDROID_Q = 29;  // Build.VERSION_CODES.Q

    public TelephonyManager() {
    }

    public TelephonyManager(android.content.Context context) {
    }

    public TelephonyManager createForSubscriptionId(int subscriptionId) {
        return this;
    }

    public TelephonyManager createForPhoneAccountHandle(
            android.telecom.PhoneAccountHandle accountHandle) {
        return this;
    }

    /**
     * 进程级权限门（TelephonyManager 实例由 C++ 侧直接分配，不走 Java 构造器，
     * 因此不依赖实例字段/构造器初始化 Context）。
     */
    private static boolean hasPermission(String permission) {
        android.content.Context context = android.app.ActivityThread.currentApplication();
        if (context == null) {
            context = new android.content.ContextWrapper();
        }
        return android.content.VmContext.checkSelfPermission(context, permission)
                == PERMISSION_GRANTED;
    }

    /**
     * AOSP 门控：API 29(Q)+ 仅持有 READ_PRIVILEGED_PHONE_STATE 的特权调用方
     * 可读取设备/订户/SIM 标识；API < 29 需要 READ_PHONE_STATE。缺权限时抛
     * SecurityException（与返回 null 的语义不同）。
     */
    private static void enforceDeviceIdentifierAccess(String method) {
        if (android.os.Build.VERSION.SDK_INT >= ANDROID_Q) {
            if (!hasPermission(PERMISSION_READ_PRIVILEGED_PHONE_STATE)) {
                throw new SecurityException(method
                        + ": caller lacks " + PERMISSION_READ_PRIVILEGED_PHONE_STATE);
            }
            return;
        }
        if (!hasPermission(PERMISSION_READ_PHONE_STATE)) {
            throw new SecurityException(method + ": requires " + PERMISSION_READ_PHONE_STATE);
        }
    }

    /**
     * VM 能力边界：本 VM 无真实 SIM/基带，不存在 IMEI/MEID/IMSI/ICCID；
     * 通过权限门后也只能返回 null，不伪造标识值。
     */
    private static String cellularDeviceIdentifier(String method) {
        enforceDeviceIdentifierAccess(method);
        return null;
    }

    /** AOSP：getLine1Number 需要 READ_PHONE_NUMBERS 或 READ_SMS，否则抛 SecurityException。 */
    private static String line1Number() {
        if (!hasPermission(PERMISSION_READ_PHONE_NUMBERS)
                && !hasPermission(PERMISSION_READ_SMS)) {
            throw new SecurityException(
                    "getLine1Number: requires " + PERMISSION_READ_PHONE_NUMBERS
                    + " or " + PERMISSION_READ_SMS);
        }
        // VM 能力边界：无 SIM/基带，无法提供本机号码；返回 null，不伪造。
        return null;
    }

    public String getDeviceId() { return cellularDeviceIdentifier("getDeviceId"); }
    public String getDeviceId(int slotIndex) { return cellularDeviceIdentifier("getDeviceId"); }
    public String getImei() { return cellularDeviceIdentifier("getImei"); }
    public String getImei(int slotIndex) { return cellularDeviceIdentifier("getImei"); }
    public String getMeid() { return cellularDeviceIdentifier("getMeid"); }
    public String getMeid(int slotIndex) { return cellularDeviceIdentifier("getMeid"); }
    public String getSubscriberId() { return cellularDeviceIdentifier("getSubscriberId"); }
    public String getSubscriberId(int slotIndex) { return cellularDeviceIdentifier("getSubscriberId"); }
    public String getSimSerialNumber() { return cellularDeviceIdentifier("getSimSerialNumber"); }
    public String getSimSerialNumber(int slotIndex) { return cellularDeviceIdentifier("getSimSerialNumber"); }
    public String getLine1Number() { return line1Number(); }
    public String getLine1Number(int slotIndex) { return line1Number(); }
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

    public int getDataNetworkType() { return getNetworkType(); }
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

    /**
     * 最近一次 listen() 的监听器与事件掩码。
     *
     * <p>实例由 C++ 侧直接分配、不走 Java 构造器，所以用静态态保存，避免实例字段
     * 未初始化。VM 无真实基带：注册照常接受，但不会有任何状态变化回调。
     */
    private static PhoneStateListener sListener;
    private static int sListenerEvents = PhoneStateListener.LISTEN_NONE;

    /**
     * AOSP TelephonyManager.listen：注册/注销电话状态监听。
     *
     * <p>VM 能力边界：无基带、无电话状态机，注册后不会产生任何回调（不伪造信号/
     * 通话状态变化）；{@code listener == null} 或 {@code events == LISTEN_NONE}
     * 按 AOSP 注销。
     */
    private TelephonyCallback activeTelephonyCallback;

    public void registerTelephonyCallback(java.util.concurrent.Executor executor,
                                          TelephonyCallback callback) {
        if (callback == null) {
            throw new NullPointerException("callback must not be null");
        }
        this.activeTelephonyCallback = callback;
        if (callback instanceof TelephonyCallback.CallStateListener && executor != null) {
            final TelephonyCallback.CallStateListener listener =
                    (TelephonyCallback.CallStateListener) callback;
            try {
                executor.execute(new Runnable() {
                    @Override public void run() {
                        listener.onCallStateChanged(CALL_STATE_IDLE);
                    }
                });
            } catch (RuntimeException ignored) {
            }
        }
    }

    public void unregisterTelephonyCallback(TelephonyCallback callback) {
        if (callback != null && this.activeTelephonyCallback == callback) {
            this.activeTelephonyCallback = null;
        }
    }

    public void listen(PhoneStateListener listener, int events) {
        if (listener == null || events == PhoneStateListener.LISTEN_NONE) {
            sListener = null;
            sListenerEvents = PhoneStateListener.LISTEN_NONE;
            return;
        }
        sListener = listener;
        sListenerEvents = events;
    }

    /**
     * AOSP TelephonyManager.getSignalStrength：当前信号强度。
     *
     * <p>VM 能力边界：无基带，无法提供真实信号强度，返回 null（AOSP 在取不到时
     * 同样返回 null），不伪造数值。
     */
    public SignalStrength getSignalStrength() {
        return null;
    }

    /** AOSP：逻辑 modem 数量；VM 单基带投影，固定 1。 */
    public int getPhoneCount() {
        return 1;
    }

    public int getActiveModemCount() {
        return 1;
    }

    public class CellInfoCallback {

        public static final int ERROR_MODEM_ERROR = 2;
        public static final int ERROR_TIMEOUT = 1;

        public CellInfoCallback() {
        }

        public void onCellInfo(java.util.List<android.telephony.CellInfo> a0) {
        }

        public void onError(int a0, java.lang.Throwable a1) {
        }
    }

    public class UssdResponseCallback {


        public UssdResponseCallback() {
        }

        public void onReceiveUssdResponse(android.telephony.TelephonyManager a0, java.lang.String a1, java.lang.CharSequence a2) {
        }

        public void onReceiveUssdResponseFailed(android.telephony.TelephonyManager a0, java.lang.String a1, int a2) {
        }
    }
}
