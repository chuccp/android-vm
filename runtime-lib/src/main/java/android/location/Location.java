package android.location;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

/**
 * Guest 侧 android.location.Location（AOSP 公开面）。
 *
 * <p>纯数据载体：经纬度/海拔/速度/方位/精度与各自的 has* 存在位，时间与
 * elapsedRealtimeNanos、extras Bundle。距离与方位按 AOSP 的 Vincenty 反解
 * （WGS84 椭球）计算，不依赖任何定位后端。
 */
public class Location implements Parcelable {

    public static final String EXTRA_COORDINATES = "coordinates";
    public static final int FORMAT_DEGREES = 0;
    public static final int FORMAT_MINUTES = 1;
    public static final int FORMAT_SECONDS = 2;

    private String mProvider;
    private double mLatitude;
    private double mLongitude;
    private boolean mHasAltitude;
    private double mAltitude;
    private boolean mHasSpeed;
    private float mSpeed;
    private boolean mHasBearing;
    private float mBearing;
    private boolean mHasAccuracy;
    private float mAccuracy;
    private boolean mHasVerticalAccuracy;
    private float mVerticalAccuracyMeters;
    private boolean mHasSpeedAccuracy;
    private float mSpeedAccuracyMetersPerSecond;
    private boolean mHasBearingAccuracy;
    private float mBearingAccuracyDegrees;
    private long mTime;
    private long mElapsedRealtimeNanos;
    private boolean mHasElapsedRealtimeUncertaintyNanos;
    private double mElapsedRealtimeUncertaintyNanos;
    private Bundle mExtras;
    private boolean mIsFromMockProvider;

    public Location(String provider) {
        mProvider = provider;
    }

    public Location(Location l) {
        set(l);
    }

    public void set(Location l) {
        if (l == null) return;
        mProvider = l.mProvider;
        mLatitude = l.mLatitude;
        mLongitude = l.mLongitude;
        mHasAltitude = l.mHasAltitude;
        mAltitude = l.mAltitude;
        mHasSpeed = l.mHasSpeed;
        mSpeed = l.mSpeed;
        mHasBearing = l.mHasBearing;
        mBearing = l.mBearing;
        mHasAccuracy = l.mHasAccuracy;
        mAccuracy = l.mAccuracy;
        mHasVerticalAccuracy = l.mHasVerticalAccuracy;
        mVerticalAccuracyMeters = l.mVerticalAccuracyMeters;
        mHasSpeedAccuracy = l.mHasSpeedAccuracy;
        mSpeedAccuracyMetersPerSecond = l.mSpeedAccuracyMetersPerSecond;
        mHasBearingAccuracy = l.mHasBearingAccuracy;
        mBearingAccuracyDegrees = l.mBearingAccuracyDegrees;
        mTime = l.mTime;
        mElapsedRealtimeNanos = l.mElapsedRealtimeNanos;
        mHasElapsedRealtimeUncertaintyNanos = l.mHasElapsedRealtimeUncertaintyNanos;
        mElapsedRealtimeUncertaintyNanos = l.mElapsedRealtimeUncertaintyNanos;
        mExtras = l.mExtras == null ? null : new Bundle(l.mExtras);
        mIsFromMockProvider = l.mIsFromMockProvider;
    }

    public String getProvider() {
        return mProvider;
    }

    public void setProvider(String provider) {
        mProvider = provider;
    }

    public double getLatitude() {
        return mLatitude;
    }

    public void setLatitude(double latitude) {
        mLatitude = latitude;
    }

    public double getLongitude() {
        return mLongitude;
    }

    public void setLongitude(double longitude) {
        mLongitude = longitude;
    }

    public boolean hasAltitude() {
        return mHasAltitude;
    }

    public double getAltitude() {
        return mAltitude;
    }

    public void setAltitude(double altitude) {
        mAltitude = altitude;
        mHasAltitude = true;
    }

    public void removeAltitude() {
        mAltitude = 0.0;
        mHasAltitude = false;
    }

    public boolean hasSpeed() {
        return mHasSpeed;
    }

    public float getSpeed() {
        return mSpeed;
    }

    public void setSpeed(float speed) {
        mSpeed = speed;
        mHasSpeed = true;
    }

    public void removeSpeed() {
        mSpeed = 0.0f;
        mHasSpeed = false;
    }

    public boolean hasBearing() {
        return mHasBearing;
    }

    public float getBearing() {
        return mBearing;
    }

    public void setBearing(float bearing) {
        mBearing = bearing;
        mHasBearing = true;
    }

    public void removeBearing() {
        mBearing = 0.0f;
        mHasBearing = false;
    }

    public boolean hasAccuracy() {
        return mHasAccuracy;
    }

    public float getAccuracy() {
        return mAccuracy;
    }

    public void setAccuracy(float accuracy) {
        mAccuracy = accuracy;
        mHasAccuracy = true;
    }

    public void removeAccuracy() {
        mAccuracy = 0.0f;
        mHasAccuracy = false;
    }

    public boolean hasVerticalAccuracy() {
        return mHasVerticalAccuracy;
    }

    public float getVerticalAccuracyMeters() {
        return mVerticalAccuracyMeters;
    }

    public void setVerticalAccuracyMeters(float verticalAccuracyMeters) {
        mVerticalAccuracyMeters = verticalAccuracyMeters;
        mHasVerticalAccuracy = true;
    }

    public void removeVerticalAccuracy() {
        mVerticalAccuracyMeters = 0.0f;
        mHasVerticalAccuracy = false;
    }

    public boolean hasSpeedAccuracy() {
        return mHasSpeedAccuracy;
    }

    public float getSpeedAccuracyMetersPerSecond() {
        return mSpeedAccuracyMetersPerSecond;
    }

    public void setSpeedAccuracyMetersPerSecond(float speedAccuracyMetersPerSecond) {
        mSpeedAccuracyMetersPerSecond = speedAccuracyMetersPerSecond;
        mHasSpeedAccuracy = true;
    }

    public void removeSpeedAccuracy() {
        mSpeedAccuracyMetersPerSecond = 0.0f;
        mHasSpeedAccuracy = false;
    }

    public boolean hasBearingAccuracy() {
        return mHasBearingAccuracy;
    }

    public float getBearingAccuracyDegrees() {
        return mBearingAccuracyDegrees;
    }

    public void setBearingAccuracyDegrees(float bearingAccuracyDegrees) {
        mBearingAccuracyDegrees = bearingAccuracyDegrees;
        mHasBearingAccuracy = true;
    }

    public void removeBearingAccuracy() {
        mBearingAccuracyDegrees = 0.0f;
        mHasBearingAccuracy = false;
    }

    public long getTime() {
        return mTime;
    }

    public void setTime(long time) {
        mTime = time;
    }

    public long getElapsedRealtimeNanos() {
        return mElapsedRealtimeNanos;
    }

    public void setElapsedRealtimeNanos(long elapsedRealtimeNanos) {
        mElapsedRealtimeNanos = elapsedRealtimeNanos;
    }

    public boolean hasElapsedRealtimeUncertaintyNanos() {
        return mHasElapsedRealtimeUncertaintyNanos;
    }

    public double getElapsedRealtimeUncertaintyNanos() {
        return mElapsedRealtimeUncertaintyNanos;
    }

    public void setElapsedRealtimeUncertaintyNanos(double uncertaintyNanos) {
        mElapsedRealtimeUncertaintyNanos = uncertaintyNanos;
        mHasElapsedRealtimeUncertaintyNanos = true;
    }

    public Bundle getExtras() {
        return mExtras;
    }

    public void setExtras(Bundle extras) {
        mExtras = extras == null ? null : new Bundle(extras);
    }

    public boolean isFromMockProvider() {
        return mIsFromMockProvider;
    }

    public void setIsFromMockProvider(boolean isFromMockProvider) {
        mIsFromMockProvider = isFromMockProvider;
    }

    // AOSP 隐藏兼容面：部分三方 SDK 直接调用 isMock()/setMock()。
    public boolean isMock() {
        return mIsFromMockProvider;
    }

    public void setMock(boolean mock) {
        mIsFromMockProvider = mock;
    }

    // ---- 距离/方位（WGS84 Vincenty 反解，对照 AOSP computeDistanceAndBearing）----

    private static final class BearingDistance {
        float distance;
        float initialBearing;
        float finalBearing;
    }

    private static void computeDistanceAndBearing(double lat1, double lon1,
                                                  double lat2, double lon2,
                                                  BearingDistance out) {
        final int maxIters = 20;
        lat1 *= Math.PI / 180.0;
        lat2 *= Math.PI / 180.0;
        lon1 *= Math.PI / 180.0;
        lon2 *= Math.PI / 180.0;

        final double a = 6378137.0;
        final double b = 6356752.3142;
        final double f = (a - b) / a;
        final double aSqMinusBSqOverBSq = (a * a - b * b) / (b * b);

        final double L = lon2 - lon1;
        double A = 0.0;
        final double U1 = Math.atan((1 - f) * Math.tan(lat1));
        final double U2 = Math.atan((1 - f) * Math.tan(lat2));
        final double cosU1 = Math.cos(U1);
        final double cosU2 = Math.cos(U2);
        final double sinU1 = Math.sin(U1);
        final double sinU2 = Math.sin(U2);
        final double cosU1cosU2 = cosU1 * cosU2;
        final double sinU1sinU2 = sinU1 * sinU2;

        double sigma = 0.0;
        double deltaSigma = 0.0;
        double cosSqAlpha;
        double cos2SM;
        double cosSigma;
        double sinSigma;
        double cosLambda = 0.0;
        double sinLambda = 0.0;

        double lambda = L;
        for (int iter = 0; iter < maxIters; iter++) {
            final double lambdaOrig = lambda;
            cosLambda = Math.cos(lambda);
            sinLambda = Math.sin(lambda);
            final double t1 = cosU2 * sinLambda;
            final double t2 = cosU1cosU2 - sinU1sinU2 * cosLambda;
            final double sinSqSigma = t1 * t1 + t2 * t2;
            sinSigma = Math.sqrt(sinSqSigma);
            cosSigma = sinU1sinU2 + cosU1cosU2 * cosLambda;
            sigma = Math.atan2(sinSigma, cosSigma);
            final double sinAlpha = (sinSigma == 0) ? 0.0
                    : cosU1cosU2 * sinLambda / sinSigma;
            cosSqAlpha = 1 - sinAlpha * sinAlpha;
            cos2SM = (cosSqAlpha == 0) ? 0.0
                    : cosSigma - 2 * sinU1sinU2 / cosSqAlpha;

            final double uSquared = cosSqAlpha * aSqMinusBSqOverBSq;
            A = 1 + uSquared / 16384
                    * (4096 + uSquared * (-768 + uSquared * (320 - 175 * uSquared)));
            final double B = uSquared / 1024
                    * (256 + uSquared * (-128 + uSquared * (74 - 47 * uSquared)));
            final double C = f / 16 * cosSqAlpha * (4 + f * (4 - 3 * cosSqAlpha));
            final double cos2SMSq = cos2SM * cos2SM;
            deltaSigma = B * sinSigma
                    * (cos2SM + (B / 4)
                    * (cosSigma * (-1 + 2 * cos2SMSq)
                    - (B / 6) * cos2SM
                    * (-3 + 4 * sinSigma * sinSigma)
                    * (-3 + 4 * cos2SMSq)));

            lambda = L + (1 - C) * f * sinAlpha
                    * (sigma + C * sinSigma
                    * (cos2SM + C * cosSigma * (-1 + 2 * cos2SM * cos2SM)));

            final double delta = (lambda - lambdaOrig) / lambda;
            if (Math.abs(delta) < 1.0e-12) break;
        }

        out.distance = (float) (b * A * (sigma - deltaSigma));
        float initialBearing = (float) Math.atan2(cosU2 * sinLambda,
                cosU1 * sinU2 - sinU1 * cosU2 * cosLambda);
        initialBearing *= 180.0 / Math.PI;
        out.initialBearing = initialBearing;
        float finalBearing = (float) Math.atan2(cosU1 * sinLambda,
                -sinU1 * cosU2 + cosU1 * sinU2 * cosLambda);
        finalBearing *= 180.0 / Math.PI;
        out.finalBearing = finalBearing;
    }

    public static void distanceBetween(double startLatitude, double startLongitude,
                                       double endLatitude, double endLongitude,
                                       float[] results) {
        if (results == null || results.length < 1) {
            throw new IllegalArgumentException("results is null or has length < 1");
        }
        BearingDistance out = new BearingDistance();
        computeDistanceAndBearing(startLatitude, startLongitude,
                endLatitude, endLongitude, out);
        results[0] = out.distance;
        if (results.length > 1) results[1] = out.initialBearing;
        if (results.length > 2) results[2] = out.finalBearing;
    }

    public float distanceTo(Location dest) {
        BearingDistance out = new BearingDistance();
        computeDistanceAndBearing(mLatitude, mLongitude,
                dest.mLatitude, dest.mLongitude, out);
        return out.distance;
    }

    public float bearingTo(Location dest) {
        BearingDistance out = new BearingDistance();
        computeDistanceAndBearing(mLatitude, mLongitude,
                dest.mLatitude, dest.mLongitude, out);
        return out.initialBearing;
    }

    public static String convert(double coordinate, int outputType) {
        if (coordinate < -180.0 || coordinate > 180.0) return null;
        StringBuilder sb = new StringBuilder();
        if (outputType == FORMAT_MINUTES || outputType == FORMAT_SECONDS) {
            int degrees = (int) Math.floor(coordinate);
            sb.append(degrees);
            sb.append(':');
            coordinate -= degrees;
            coordinate *= 60.0;
            if (outputType == FORMAT_SECONDS) {
                int minutes = (int) Math.floor(coordinate);
                sb.append(minutes);
                sb.append(':');
                coordinate -= minutes;
                coordinate *= 60.0;
            }
        }
        sb.append(coordinate);
        return sb.toString();
    }

    @Override
    public String toString() {
        StringBuilder s = new StringBuilder();
        s.append("Location[");
        s.append(mProvider);
        s.append(" ");
        s.append(String.format("%.6f,%.6f", mLatitude, mLongitude));
        if (mHasAccuracy) s.append(" acc=").append(mAccuracy);
        if (mHasAltitude) s.append(" alt=").append(mAltitude);
        if (mHasSpeed) s.append(" vel=").append(mSpeed);
        if (mHasBearing) s.append(" bear=").append(mBearing);
        if (mTime != 0) s.append(" t=").append(mTime);
        s.append("]");
        return s.toString();
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel parcel, int flags) {
        parcel.writeString(mProvider);
        parcel.writeDouble(mLatitude);
        parcel.writeDouble(mLongitude);
        parcel.writeByte((byte) (mHasAltitude ? 1 : 0));
        parcel.writeDouble(mAltitude);
        parcel.writeByte((byte) (mHasSpeed ? 1 : 0));
        parcel.writeFloat(mSpeed);
        parcel.writeByte((byte) (mHasBearing ? 1 : 0));
        parcel.writeFloat(mBearing);
        parcel.writeByte((byte) (mHasAccuracy ? 1 : 0));
        parcel.writeFloat(mAccuracy);
        parcel.writeByte((byte) (mHasVerticalAccuracy ? 1 : 0));
        parcel.writeFloat(mVerticalAccuracyMeters);
        parcel.writeByte((byte) (mHasSpeedAccuracy ? 1 : 0));
        parcel.writeFloat(mSpeedAccuracyMetersPerSecond);
        parcel.writeByte((byte) (mHasBearingAccuracy ? 1 : 0));
        parcel.writeFloat(mBearingAccuracyDegrees);
        parcel.writeLong(mTime);
        parcel.writeLong(mElapsedRealtimeNanos);
        parcel.writeByte((byte) (mHasElapsedRealtimeUncertaintyNanos ? 1 : 0));
        parcel.writeDouble(mElapsedRealtimeUncertaintyNanos);
        parcel.writeBundle(mExtras);
        parcel.writeByte((byte) (mIsFromMockProvider ? 1 : 0));
    }

    public static final Creator<Location> CREATOR = new Creator<Location>() {
        @Override
        public Location createFromParcel(Parcel parcel) {
            Location l = new Location(parcel.readString());
            l.mLatitude = parcel.readDouble();
            l.mLongitude = parcel.readDouble();
            l.mHasAltitude = parcel.readByte() != 0;
            l.mAltitude = parcel.readDouble();
            l.mHasSpeed = parcel.readByte() != 0;
            l.mSpeed = parcel.readFloat();
            l.mHasBearing = parcel.readByte() != 0;
            l.mBearing = parcel.readFloat();
            l.mHasAccuracy = parcel.readByte() != 0;
            l.mAccuracy = parcel.readFloat();
            l.mHasVerticalAccuracy = parcel.readByte() != 0;
            l.mVerticalAccuracyMeters = parcel.readFloat();
            l.mHasSpeedAccuracy = parcel.readByte() != 0;
            l.mSpeedAccuracyMetersPerSecond = parcel.readFloat();
            l.mHasBearingAccuracy = parcel.readByte() != 0;
            l.mBearingAccuracyDegrees = parcel.readFloat();
            l.mTime = parcel.readLong();
            l.mElapsedRealtimeNanos = parcel.readLong();
            l.mHasElapsedRealtimeUncertaintyNanos = parcel.readByte() != 0;
            l.mElapsedRealtimeUncertaintyNanos = parcel.readDouble();
            l.mExtras = parcel.readBundle();
            l.mIsFromMockProvider = parcel.readByte() != 0;
            return l;
        }

        @Override
        public Location[] newArray(int size) {
            return new Location[size];
        }
    };
}
