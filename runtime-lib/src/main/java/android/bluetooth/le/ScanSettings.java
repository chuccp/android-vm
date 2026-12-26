package android.bluetooth.le;

import android.os.Parcel;
import android.os.Parcelable;

/** Guest side minimal ScanSettings / Builder（AOSP public surface）。 */
public final class ScanSettings implements Parcelable {
    public static final int SCAN_MODE_LOW_POWER = 0;
    public static final int SCAN_MODE_BALANCED = 1;
    public static final int SCAN_MODE_LOW_LATENCY = 2;
    public static final int SCAN_MODE_OPPORTUNISTIC = -1;

    public static final int CALLBACK_TYPE_ALL_MATCHES = 1;
    public static final int CALLBACK_TYPE_FIRST_MATCH = 2;
    public static final int CALLBACK_TYPE_MATCH_LOST = 4;
    public static final int CALLBACK_TYPE_ALL_MATCHES_AUTO_BATCH = 3;

    public static final int MATCH_MODE_AGGRESSIVE = 1;
    public static final int MATCH_MODE_STICKY = 2;
    public static final int MATCH_NUM_ONE_ADVERTISEMENT = 1;
    public static final int MATCH_NUM_FEW_ADVERTISEMENT = 2;
    public static final int MATCH_NUM_MAX_ADVERTISEMENT = 3;
    public static final int PHY_LE_ALL_SUPPORTED = 255;
    public static final long AUTO_BATCH_MIN_REPORT_DELAY_MILLIS = 10000;

    public static final Parcelable.Creator<ScanSettings> CREATOR =
            new Parcelable.Creator<ScanSettings>() {
                @Override public ScanSettings createFromParcel(Parcel source) { return null; }
                @Override public ScanSettings[] newArray(int size) { return new ScanSettings[size]; }
            };

    private final int mScanMode;
    private final int mCallbackType;
    private final int mMatchMode;
    private final int mNumOfMatches;
    private final boolean mLegacy;
    private final int mPhy;
    private final long mReportDelayMillis;

    private ScanSettings(Builder b) {
        mScanMode = b.mScanMode;
        mCallbackType = b.mCallbackType;
        mMatchMode = b.mMatchMode;
        mNumOfMatches = b.mNumOfMatches;
        mLegacy = b.mLegacy;
        mPhy = b.mPhy;
        mReportDelayMillis = b.mReportDelayMillis;
    }

    public static final class Builder {
        private int mScanMode = SCAN_MODE_LOW_POWER;
        private int mCallbackType = CALLBACK_TYPE_ALL_MATCHES;
        private int mMatchMode = MATCH_MODE_AGGRESSIVE;
        private int mNumOfMatches = MATCH_NUM_MAX_ADVERTISEMENT;
        private boolean mLegacy = true;
        private int mPhy = PHY_LE_ALL_SUPPORTED;
        private long mReportDelayMillis = 0;

        public Builder() {}

        public Builder setScanMode(int scanMode) {
            mScanMode = scanMode;
            return this;
        }

        public Builder setReportDelay(long reportDelayMillis) {
            mReportDelayMillis = reportDelayMillis;
            return this;
        }

        public Builder setCallbackType(int callbackType) {
            mCallbackType = callbackType;
            return this;
        }

        public Builder setMatchMode(int matchMode) {
            mMatchMode = matchMode;
            return this;
        }

        public Builder setNumOfMatches(int numOfMatches) {
            mNumOfMatches = numOfMatches;
            return this;
        }

        public Builder setLegacy(boolean legacy) {
            mLegacy = legacy;
            return this;
        }

        public Builder setPhy(int phy) {
            mPhy = phy;
            return this;
        }

        public ScanSettings build() { return new ScanSettings(this); }
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) {}

    public int getScanMode() { return mScanMode; }
    public int getCallbackType() { return mCallbackType; }
    public int getScanResultType() { return 0; }
    public int getMatchMode() { return mMatchMode; }
    public int getNumOfMatches() { return mNumOfMatches; }
    public boolean getLegacy() { return mLegacy; }
    public int getPhy() { return mPhy; }
    public long getReportDelayMillis() { return mReportDelayMillis; }
}