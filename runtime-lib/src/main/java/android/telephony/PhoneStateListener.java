package android.telephony;

import java.util.concurrent.Executor;

/** Minimal AOSP android.telephony.PhoneStateListener surface. */
public class PhoneStateListener {
    public static final int LISTEN_NONE = 0;
    public static final int LISTEN_SERVICE_STATE = 1;
    public static final int LISTEN_SIGNAL_STRENGTHS = 0x100;
    public static final int LISTEN_CALL_STATE = 0x20;
    public static final int LISTEN_DATA_CONNECTION_STATE = 0x40;
    public static final int LISTEN_CELL_INFO = 0x400;
    public static final int LISTEN_CELL_LOCATION = 0x10;
    public static final int LISTEN_DATA_ACTIVITY = 0x80;
    public static final int LISTEN_DISPLAY_INFO_CHANGED = 0x80000;

    public PhoneStateListener() {}
    public PhoneStateListener(Executor executor) {}

    public void onServiceStateChanged(ServiceState serviceState) {}
    public void onSignalStrengthsChanged(SignalStrength signalStrength) {}
    public void onCallStateChanged(int state, String phoneNumber) {}
    public void onDataConnectionStateChanged(int state) {}
    public void onDataConnectionStateChanged(int state, int networkType) {}
    public void onDataActivity(int direction) {}
    public void onCellLocationChanged(CellLocation location) {}
    public void onCellInfoChanged(java.util.List<CellInfo> cellInfo) {}
    public void onDisplayInfoChanged(TelephonyDisplayInfo telephonyDisplayInfo) {}
}
