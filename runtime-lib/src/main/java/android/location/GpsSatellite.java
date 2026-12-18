package android.location;

/**
 * Guest 侧 android.location.GpsSatellite（AOSP 公开面）。
 *
 * <p>单颗卫星的观测值载体。VM 无 GNSS 后端，本类只承载数值。
 */
public final class GpsSatellite {

    private int mPrn;
    private float mSnr;
    private float mElevation;
    private float mAzimuth;
    private boolean mHasEphemeris;
    private boolean mHasAlmanac;
    private boolean mUsedInFix;

    public GpsSatellite(int prn) {
        mPrn = prn;
    }

    public int getPrn() {
        return mPrn;
    }

    public float getSnr() {
        return mSnr;
    }

    public float getElevation() {
        return mElevation;
    }

    public float getAzimuth() {
        return mAzimuth;
    }

    public boolean hasEphemeris() {
        return mHasEphemeris;
    }

    public boolean hasAlmanac() {
        return mHasAlmanac;
    }

    public boolean usedInFix() {
        return mUsedInFix;
    }

    public void setSnr(float snr) {
        mSnr = snr;
    }

    public void setElevation(float elevation) {
        mElevation = elevation;
    }

    public void setAzimuth(float azimuth) {
        mAzimuth = azimuth;
    }

    public void setHasEphemeris(boolean value) {
        mHasEphemeris = value;
    }

    public void setHasAlmanac(boolean value) {
        mHasAlmanac = value;
    }

    public void setUsedInFix(boolean value) {
        mUsedInFix = value;
    }
}
