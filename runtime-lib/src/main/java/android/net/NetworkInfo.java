package android.net;

import android.os.Parcel;
import android.os.Parcelable;

/** Minimal AOSP android.net.NetworkInfo value type. */
public class NetworkInfo implements Parcelable {
    public enum State {
        CONNECTING, CONNECTED, SUSPENDED, DISCONNECTING, DISCONNECTED, UNKNOWN
    }

    public enum DetailedState {
        IDLE, SCANNING, CONNECTING, AUTHENTICATING, OBTAINING_IPADDR,
        CONNECTED, SUSPENDED, DISCONNECTING, DISCONNECTED, FAILED,
        BLOCKED, VERIFYING_POOR_LINK, CAPTIVE_PORTAL_CHECK
    }

    private final int mType;
    private int mSubtype;
    private State mState = State.CONNECTED;
    private DetailedState mDetailedState = DetailedState.CONNECTED;
    private String mTypeName;
    private String mSubtypeName = "";
    private String mExtraInfo;
    private String mReason;
    private boolean mIsAvailable = true;
    private boolean mIsFailover;
    private boolean mIsRoaming = false;

    public NetworkInfo(int type) {
        this(type, 0);
    }

    public NetworkInfo(int type, int subtype) {
        mType = type;
        mSubtype = subtype;
        mTypeName = typeName(type);
    }

    private static String typeName(int type) {
        switch (type) {
            case 0: return "MOBILE";
            case 1: return "WIFI";
            case 2: return "MOBILE_MMS";
            case 3: return "MOBILE_SUPL";
            case 4: return "MOBILE_DUN";
            case 5: return "MOBILE_HIPRI";
            case 6: return "WIMAX";
            case 7: return "BLUETOOTH";
            case 8: return "DUMMY";
            case 9: return "ETHERNET";
            default: return "UNKNOWN";
        }
    }

    public int getType() { return mType; }
    public int getSubtype() { return mSubtype; }
    public String getTypeName() { return mTypeName; }
    public String getSubtypeName() { return mSubtypeName; }
    public void setSubtype(int subtype, String subtypeName) {
        mSubtype = subtype;
        mSubtypeName = subtypeName == null ? "" : subtypeName;
    }
    public boolean isConnected() { return mState == State.CONNECTED; }
    public boolean isConnectedOrConnecting() {
        return mState == State.CONNECTED || mState == State.CONNECTING;
    }
    public boolean isAvailable() { return mIsAvailable; }
    public void setAvailable(boolean available) { mIsAvailable = available; }
    public boolean isFailover() { return mIsFailover; }
    public void setFailover(boolean failover) { mIsFailover = failover; }
    public boolean isRoaming() { return mIsRoaming; }
    public void setRoaming(boolean roaming) { mIsRoaming = roaming; }
    public State getState() { return mState; }
    public DetailedState getDetailedState() { return mDetailedState; }
    public void setDetailedState(DetailedState detailedState, String reason, String extraInfo) {
        mDetailedState = detailedState;
        mReason = reason;
        mExtraInfo = extraInfo;
        switch (detailedState) {
            case CONNECTED: mState = State.CONNECTED; break;
            case CONNECTING:
            case AUTHENTICATING:
            case OBTAINING_IPADDR:
            case VERIFYING_POOR_LINK:
            case CAPTIVE_PORTAL_CHECK: mState = State.CONNECTING; break;
            case SUSPENDED: mState = State.SUSPENDED; break;
            case DISCONNECTING: mState = State.DISCONNECTING; break;
            case DISCONNECTED:
            case FAILED:
            case BLOCKED: mState = State.DISCONNECTED; break;
            default: mState = State.UNKNOWN; break;
        }
    }
    public String getExtraInfo() { return mExtraInfo; }
    public void setExtraInfo(String extraInfo) { mExtraInfo = extraInfo; }
    public String getReason() { return mReason; }

    @Override
    public int describeContents() { return 0; }

    private NetworkInfo(Parcel in) {
        mType = in.readInt();
        mSubtype = in.readInt();
        mState = State.valueOf(in.readString());
        mDetailedState = DetailedState.valueOf(in.readString());
        mTypeName = in.readString();
        mSubtypeName = in.readString();
        mExtraInfo = in.readString();
        mReason = in.readString();
        mIsAvailable = in.readInt() != 0;
        mIsFailover = in.readInt() != 0;
        mIsRoaming = in.readInt() != 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(mType);
        dest.writeInt(mSubtype);
        dest.writeString(mState.name());
        dest.writeString(mDetailedState.name());
        dest.writeString(mTypeName);
        dest.writeString(mSubtypeName);
        dest.writeString(mExtraInfo);
        dest.writeString(mReason);
        dest.writeInt(mIsAvailable ? 1 : 0);
        dest.writeInt(mIsFailover ? 1 : 0);
        dest.writeInt(mIsRoaming ? 1 : 0);
    }

    @Override
    public String toString() {
        return "NetworkInfo{typeName=" + mTypeName + ", state=" + mState
                + ", detailedState=" + mDetailedState + "}";
    }

    public static final Parcelable.Creator<NetworkInfo> CREATOR =
            new Parcelable.Creator<NetworkInfo>() {
                @Override
                public NetworkInfo createFromParcel(Parcel in) {
                    return new NetworkInfo(in);
                }
                @Override
                public NetworkInfo[] newArray(int size) {
                    return new NetworkInfo[size];
                }
            };
}
