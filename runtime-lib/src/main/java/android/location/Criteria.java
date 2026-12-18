package android.location;

/**
 * Guest 侧 android.location.Criteria（AOSP 公开面）。
 *
 * <p>纯条件载体：provider 选择条件，不含任何定位后端状态。
 */
public class Criteria {

    public static final int ACCURACY_FINE = 1;
    public static final int ACCURACY_COARSE = 2;
    public static final int ACCURACY_MEDIUM = 3;
    public static final int ACCURACY_LOW = 4;

    public static final int NO_REQUIREMENT = 0;
    public static final int POWER_LOW = 1;
    public static final int POWER_MEDIUM = 2;
    public static final int POWER_HIGH = 3;

    private int mHorizontalAccuracy = NO_REQUIREMENT;
    private int mVerticalAccuracy = NO_REQUIREMENT;
    private int mBearingAccuracy = NO_REQUIREMENT;
    private int mSpeedAccuracy = NO_REQUIREMENT;
    private int mPowerRequirement = NO_REQUIREMENT;
    private boolean mAltitudeRequired;
    private boolean mBearingRequired;
    private boolean mSpeedRequired;
    private boolean mCostAllowed = true;

    public Criteria() {
    }

    public Criteria(Criteria criteria) {
        if (criteria == null) return;
        mHorizontalAccuracy = criteria.mHorizontalAccuracy;
        mVerticalAccuracy = criteria.mVerticalAccuracy;
        mBearingAccuracy = criteria.mBearingAccuracy;
        mSpeedAccuracy = criteria.mSpeedAccuracy;
        mPowerRequirement = criteria.mPowerRequirement;
        mAltitudeRequired = criteria.mAltitudeRequired;
        mBearingRequired = criteria.mBearingRequired;
        mSpeedRequired = criteria.mSpeedRequired;
        mCostAllowed = criteria.mCostAllowed;
    }

    public void setAccuracy(int accuracy) {
        if (accuracy != NO_REQUIREMENT && accuracy != ACCURACY_FINE
                && accuracy != ACCURACY_COARSE) {
            throw new IllegalArgumentException("accuracy=" + accuracy);
        }
        mHorizontalAccuracy = accuracy;
    }

    public int getAccuracy() {
        return mHorizontalAccuracy;
    }

    public void setHorizontalAccuracy(int accuracy) {
        mHorizontalAccuracy = accuracy;
    }

    public int getHorizontalAccuracy() {
        return mHorizontalAccuracy;
    }

    public void setVerticalAccuracy(int accuracy) {
        mVerticalAccuracy = accuracy;
    }

    public int getVerticalAccuracy() {
        return mVerticalAccuracy;
    }

    public void setBearingAccuracy(int accuracy) {
        mBearingAccuracy = accuracy;
    }

    public int getBearingAccuracy() {
        return mBearingAccuracy;
    }

    public void setSpeedAccuracy(int accuracy) {
        mSpeedAccuracy = accuracy;
    }

    public int getSpeedAccuracy() {
        return mSpeedAccuracy;
    }

    public void setAltitudeRequired(boolean altitudeRequired) {
        mAltitudeRequired = altitudeRequired;
    }

    public boolean isAltitudeRequired() {
        return mAltitudeRequired;
    }

    public void setBearingRequired(boolean bearingRequired) {
        mBearingRequired = bearingRequired;
    }

    public boolean isBearingRequired() {
        return mBearingRequired;
    }

    public void setSpeedRequired(boolean speedRequired) {
        mSpeedRequired = speedRequired;
    }

    public boolean isSpeedRequired() {
        return mSpeedRequired;
    }

    public void setCostAllowed(boolean costAllowed) {
        mCostAllowed = costAllowed;
    }

    public boolean isCostAllowed() {
        return mCostAllowed;
    }

    public void setPowerRequirement(int level) {
        if (level != NO_REQUIREMENT && level != POWER_LOW
                && level != POWER_MEDIUM && level != POWER_HIGH) {
            throw new IllegalArgumentException("level=" + level);
        }
        mPowerRequirement = level;
    }

    public int getPowerRequirement() {
        return mPowerRequirement;
    }

    @Override
    public String toString() {
        return "Criteria[acc=" + mHorizontalAccuracy
                + " alt=" + mAltitudeRequired
                + " bear=" + mBearingRequired
                + " speed=" + mSpeedRequired
                + " power=" + mPowerRequirement
                + " cost=" + mCostAllowed + "]";
    }
}
