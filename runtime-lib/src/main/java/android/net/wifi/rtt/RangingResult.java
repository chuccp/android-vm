package android.net.wifi.rtt;

/**
 * Guest 侧 android.net.wifi.rtt.RangingResult（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class RangingResult implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int STATUS_FAIL = 1;
    public static final int STATUS_RESPONDER_DOES_NOT_SUPPORT_IEEE80211MC = 2;
    public static final int STATUS_SUCCESS = 0;
    public static final int UNSPECIFIED = -1;

    public RangingResult() {
    }

    public int getStatus() {
        return 0;
    }

    public android.net.MacAddress getMacAddress() {
        return null;
    }

    public android.net.wifi.aware.PeerHandle getPeerHandle() {
        return null;
    }

    public int getDistanceMm() {
        return 0;
    }

    public int getDistanceStdDevMm() {
        return 0;
    }

    public int getRssi() {
        return 0;
    }

    public int getNumAttemptedMeasurements() {
        return 0;
    }

    public int getNumSuccessfulMeasurements() {
        return 0;
    }

    public android.net.wifi.rtt.ResponderLocation getUnverifiedResponderLocation() {
        return null;
    }

    public byte[] getLci() {
        return null;
    }

    public byte[] getLcr() {
        return null;
    }

    public long getRangingTimestampMillis() {
        return 0L;
    }

    public boolean is80211mcMeasurement() {
        return false;
    }

    public boolean is80211azNtbMeasurement() {
        return false;
    }

    public long getMinTimeBetweenNtbMeasurementsMicros() {
        return 0L;
    }

    public long getMaxTimeBetweenNtbMeasurementsMicros() {
        return 0L;
    }

    public int get80211azResponderTxLtfRepetitionsCount() {
        return 0;
    }

    public int get80211azInitiatorTxLtfRepetitionsCount() {
        return 0;
    }

    public int get80211azNumberOfTxSpatialStreams() {
        return 0;
    }

    public int get80211azNumberOfRxSpatialStreams() {
        return 0;
    }

    public int getMeasurementChannelFrequencyMHz() {
        return 0;
    }

    public int getMeasurementBandwidth() {
        return 0;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public java.lang.String toString() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public final class Builder {

        public Builder() {
        }

        public android.net.wifi.rtt.RangingResult.Builder setStatus(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setMacAddress(android.net.MacAddress a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setPeerHandle(android.net.wifi.aware.PeerHandle a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setDistanceMm(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setDistanceStdDevMm(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setRssi(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setNumAttemptedMeasurements(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setNumSuccessfulMeasurements(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setLci(byte[] a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setLcr(byte[] a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setUnverifiedResponderLocation(android.net.wifi.rtt.ResponderLocation a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setRangingTimestampMillis(long a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder set80211mcMeasurement(boolean a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setMeasurementChannelFrequencyMHz(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setMeasurementBandwidth(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder set80211azNtbMeasurement(boolean a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setMinTimeBetweenNtbMeasurementsMicros(long a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder setMaxTimeBetweenNtbMeasurementsMicros(long a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder set80211azInitiatorTxLtfRepetitionsCount(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder set80211azResponderTxLtfRepetitionsCount(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder set80211azNumberOfTxSpatialStreams(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult.Builder set80211azNumberOfRxSpatialStreams(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingResult build() {
            return null;
        }
    }
}
