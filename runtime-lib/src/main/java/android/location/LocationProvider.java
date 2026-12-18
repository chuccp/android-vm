package android.location;

/**
 * Guest 侧 android.location.LocationProvider（AOSP 公开面）。
 *
 * <p>provider 描述载体。VM 无定位后端，本类只承载描述值，不产生定位数据。
 */
public class LocationProvider {

    public static final int OUT_OF_SERVICE = 0;
    public static final int TEMPORARILY_UNAVAILABLE = 1;
    public static final int AVAILABLE = 2;

    private final String mName;
    private boolean mHasMonetaryCost;
    private boolean mSupportsAltitude;
    private boolean mSupportsSpeed;
    private boolean mSupportsBearing;
    private int mPowerRequirement = Criteria.NO_REQUIREMENT;
    private int mAccuracy = Criteria.NO_REQUIREMENT;
    private boolean mHasCellRequirement;
    private boolean mHasNetworkRequirement;
    private boolean mHasSatelliteRequirement;

    public LocationProvider(String name) {
        if (name == null) throw new IllegalArgumentException("name == null");
        mName = name;
    }

    public String getName() {
        return mName;
    }

    public boolean hasMonetaryCost() {
        return mHasMonetaryCost;
    }

    public boolean supportsAltitude() {
        return mSupportsAltitude;
    }

    public boolean supportsSpeed() {
        return mSupportsSpeed;
    }

    public boolean supportsBearing() {
        return mSupportsBearing;
    }

    public int getPowerRequirement() {
        return mPowerRequirement;
    }

    public int getAccuracy() {
        return mAccuracy;
    }

    public boolean hasCellRequirement() {
        return mHasCellRequirement;
    }

    public boolean hasNetworkRequirement() {
        return mHasNetworkRequirement;
    }

    public boolean hasSatelliteRequirement() {
        return mHasSatelliteRequirement;
    }

    public void setHasMonetaryCost(boolean value) {
        mHasMonetaryCost = value;
    }

    public void setSupportsAltitude(boolean value) {
        mSupportsAltitude = value;
    }

    public void setSupportsSpeed(boolean value) {
        mSupportsSpeed = value;
    }

    public void setSupportsBearing(boolean value) {
        mSupportsBearing = value;
    }

    public void setPowerRequirement(int value) {
        mPowerRequirement = value;
    }

    public void setAccuracy(int value) {
        mAccuracy = value;
    }

    public void setHasCellRequirement(boolean value) {
        mHasCellRequirement = value;
    }

    public void setHasNetworkRequirement(boolean value) {
        mHasNetworkRequirement = value;
    }

    public void setHasSatelliteRequirement(boolean value) {
        mHasSatelliteRequirement = value;
    }

    @Override
    public String toString() {
        return "LocationProvider[" + mName + "]";
    }
}
