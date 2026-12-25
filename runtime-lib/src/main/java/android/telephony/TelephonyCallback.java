package android.telephony;

import java.util.List;

/**
 * Android API 31+ telephony callback base. Apps subclass this and register it
 * through {@link TelephonyManager#registerTelephonyCallback}. The VM exposes
 * the abstract base plus the commonly implemented nested listener interfaces;
 * concrete callback dispatch for the emulated radio is a no-op except for the
 * initial idle call state, which mirrors registering a CallStateListener.
 */
public abstract class TelephonyCallback {

    public interface ActiveDataSubscriptionIdListener {
        void onActiveDataSubscriptionIdChanged(int subId);
    }

    public interface CallStateListener {
        void onCallStateChanged(int state);
    }

    public interface CellInfoListener {
        void onCellInfoChanged(List<CellInfo> cellInfo);
    }

    public interface CellLocationListener {
        void onCellLocationChanged(CellLocation location);
    }

    public interface DataActivationStateListener {
        void onDataActivationStateChanged(int state);
    }

    public interface DataActivityListener {
        void onDataActivity(int direction);
    }

    public interface DataConnectionStateListener {
        void onDataConnectionStateChanged(int state, int networkType);
    }

    public interface EmergencyCallbackModeListener {
        void onCallBackModeStarted();
        void onCallBackModeFinished();
    }

    public interface ServiceStateListener {
        void onServiceStateChanged(ServiceState serviceState);
    }

    public interface SignalStrengthsListener {
        void onSignalStrengthsChanged(SignalStrength signalStrength);
    }

    public interface UserMobileDataStateListener {
        void onUserMobileDataStateChanged(boolean enabled);
    }

    public TelephonyCallback() {
    }
}
