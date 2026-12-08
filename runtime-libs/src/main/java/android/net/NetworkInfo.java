package android.net;

/** Legacy active-network snapshot. */
public class NetworkInfo {
    public enum State {
        CONNECTED, CONNECTING, DISCONNECTED, DISCONNECTING, SUSPENDED, UNKNOWN
    }

    public enum DetailedState {
        IDLE, SCANNING, CONNECTING, AUTHENTICATING, OBTAINING_IPADDR, CONNECTED,
        SUSPENDED, DISCONNECTING, DISCONNECTED, FAILED, BLOCKED,
        VERIFYING_POOR_LINK, CAPTIVE_PORTAL_CHECK
    }

    private final int mType;
    private final int mSubtype;
    private final String mTypeName;
    private final String mSubtypeName;
    private final String mExtraInfo;
    private final String mReason;

    public NetworkInfo() {
        this(1);
    }

    public NetworkInfo(int type) {
        mType = type;
        mSubtype = 0;
        mTypeName = type == 1 ? "WIFI" : "MOBILE";
        mSubtypeName = "";
        mExtraInfo = type == 1 ? "wifi" : "mobile";
        mReason = "(unspecified)";
    }

    public boolean isConnected() {
        return true;
    }

    public boolean isConnectedOrConnecting() {
        return true;
    }

    public boolean isAvailable() {
        return true;
    }

    public boolean isFailover() {
        return false;
    }

    public boolean isRoaming() {
        return false;
    }

    public int getType() {
        return mType;
    }

    public int getSubtype() {
        return mSubtype;
    }

    public String getTypeName() {
        return mTypeName;
    }

    public String getSubtypeName() {
        return mSubtypeName;
    }

    public String getExtraInfo() {
        return mExtraInfo;
    }

    public String getReason() {
        return mReason;
    }

    public State getState() {
        return State.CONNECTED;
    }

    public DetailedState getDetailedState() {
        return DetailedState.CONNECTED;
    }

    @Override
    public String toString() {
        return "NetworkInfo: type: " + mTypeName
                + ", state: CONNECTED/CONNECTED, reason: " + mReason
                + ", extra: " + mExtraInfo;
    }
}
