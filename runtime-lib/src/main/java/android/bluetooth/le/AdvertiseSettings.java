package android.bluetooth.le;

import android.os.Parcel;
import android.os.Parcelable;

/** Guest side minimal AdvertiseSettings / Builder（AOSP public surface）。 */
public final class AdvertiseSettings implements Parcelable {
    public static final int ADVERTISE_MODE_LOW_POWER = 0;
    public static final int ADVERTISE_MODE_BALANCED = 1;
    public static final int ADVERTISE_MODE_LOW_LATENCY = 2;
    public static final int ADVERTISE_TX_POWER_ULTRA_LOW = 0;
    public static final int ADVERTISE_TX_POWER_LOW = 1;
    public static final int ADVERTISE_TX_POWER_MEDIUM = 2;
    public static final int ADVERTISE_TX_POWER_HIGH = 3;

    public static final Parcelable.Creator<AdvertiseSettings> CREATOR =
            new Parcelable.Creator<AdvertiseSettings>() {
                @Override public AdvertiseSettings createFromParcel(Parcel source) { return null; }
                @Override public AdvertiseSettings[] newArray(int size) {
                    return new AdvertiseSettings[size];
                }
            };

    private final int mMode;
    private final int mTxPowerLevel;
    private final boolean mConnectable;
    private final int mTimeoutMillis;

    private AdvertiseSettings(Builder b) {
        mMode = b.mMode;
        mTxPowerLevel = b.mTxPowerLevel;
        mConnectable = b.mConnectable;
        mTimeoutMillis = b.mTimeoutMillis;
    }

    public static final class Builder {
        private int mMode = ADVERTISE_MODE_LOW_POWER;
        private int mTxPowerLevel = ADVERTISE_TX_POWER_MEDIUM;
        private boolean mConnectable = true;
        private boolean mDiscoverable = true;
        private int mTimeoutMillis = 0;

        public Builder() {}

        public Builder setAdvertiseMode(int advertiseMode) {
            mMode = advertiseMode;
            return this;
        }

        public Builder setTxPowerLevel(int txPowerLevel) {
            mTxPowerLevel = txPowerLevel;
            return this;
        }

        public Builder setConnectable(boolean connectable) {
            mConnectable = connectable;
            return this;
        }

        public Builder setDiscoverable(boolean discoverable) {
            mDiscoverable = discoverable;
            return this;
        }

        public Builder setTimeout(int timeoutMillis) {
            mTimeoutMillis = timeoutMillis;
            return this;
        }

        public AdvertiseSettings build() { return new AdvertiseSettings(this); }
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) {}

    public int getMode() { return mMode; }
    public int getTxPowerLevel() { return mTxPowerLevel; }
    public boolean isConnectable() { return mConnectable; }
    public boolean isDiscoverable() { return true; }
    public int getTimeout() { return mTimeoutMillis; }
}