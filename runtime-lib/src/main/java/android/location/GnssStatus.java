package android.location;

/**
 * Guest 侧 android.location.GnssStatus（AOSP 公开面）。
 *
 * <p>能力边界：VM 无 GNSS 后端，卫星数恒为 0——不伪造卫星观测。
 */
public final class GnssStatus {

    public static final int CONSTELLATION_UNKNOWN = 0;
    public static final int CONSTELLATION_GPS = 1;
    public static final int CONSTELLATION_SBAS = 2;
    public static final int CONSTELLATION_GLONASS = 3;
    public static final int CONSTELLATION_QZSS = 4;
    public static final int CONSTELLATION_BEIDOU = 5;
    public static final int CONSTELLATION_GALILEO = 6;
    public static final int CONSTELLATION_IRNSS = 7;

    private static final int NO_SATELLITE = 0;

    public int getSatelliteCount() {
        return NO_SATELLITE;
    }

    private static void checkIndex(int satelliteIndex) {
        if (satelliteIndex < 0 || satelliteIndex >= NO_SATELLITE) {
            throw new IndexOutOfBoundsException("satelliteIndex=" + satelliteIndex);
        }
    }

    public int getConstellationType(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return CONSTELLATION_UNKNOWN;
    }

    public int getSvid(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return 0;
    }

    public float getCn0DbHz(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return 0.0f;
    }

    public float getElevationDegrees(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return 0.0f;
    }

    public float getAzimuthDegrees(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return 0.0f;
    }

    public boolean hasEphemerisData(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return false;
    }

    public boolean hasAlmanacData(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return false;
    }

    public boolean usedInFix(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return false;
    }

    public boolean hasCarrierFrequencyHz(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return false;
    }

    public float getCarrierFrequencyHz(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return 0.0f;
    }

    public boolean hasBasebandCn0DbHz(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return false;
    }

    public float getBasebandCn0DbHz(int satelliteIndex) {
        checkIndex(satelliteIndex);
        return 0.0f;
    }

    @Override
    public boolean equals(Object other) {
        return other instanceof GnssStatus;
    }

    @Override
    public int hashCode() {
        return GnssStatus.class.hashCode();
    }

    public abstract static class Callback {
        public void onStarted() {
        }

        public void onStopped() {
        }

        public void onFirstFix(int ttffMillis) {
        }

        public void onSatelliteStatusChanged(GnssStatus status) {
        }
    }
}
