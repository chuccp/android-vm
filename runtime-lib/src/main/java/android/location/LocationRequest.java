package android.location;

/**
 * Guest 侧 android.location.LocationRequest（AOSP 公开面）。
 *
 * <p>纯请求参数载体：间隔/延迟/距离/次数/时长与质量档位。
 */
public final class LocationRequest {

    public static final int ACCURACY_FINE = 100;
    public static final int ACCURACY_BALANCED_POWER = 102;
    public static final int ACCURACY_LOW_POWER = 104;

    public static final int POWER_NONE = 200;
    public static final int POWER_LOW = 201;
    public static final int POWER_BALANCED = 202;
    public static final int POWER_HIGH = 203;

    private long mIntervalMillis;
    private long mMinUpdateIntervalMillis;
    private long mMaxUpdateDelayMillis;
    private float mMinUpdateDistanceMeters;
    private int mMaxUpdates = Integer.MAX_VALUE;
    private long mDurationMillis = Long.MAX_VALUE;
    private int mQuality = ACCURACY_FINE;

    private LocationRequest() {
    }

    public long getIntervalMillis() {
        return mIntervalMillis;
    }

    public long getMinUpdateIntervalMillis() {
        return mMinUpdateIntervalMillis;
    }

    public long getMaxUpdateDelayMillis() {
        return mMaxUpdateDelayMillis;
    }

    public float getMinUpdateDistanceMeters() {
        return mMinUpdateDistanceMeters;
    }

    public int getMaxUpdates() {
        return mMaxUpdates;
    }

    public long getDurationMillis() {
        return mDurationMillis;
    }

    public int getQuality() {
        return mQuality;
    }

    public static final class Builder {

        private final LocationRequest mRequest;

        public Builder(long intervalMillis) {
            mRequest = new LocationRequest();
            setIntervalMillis(intervalMillis);
        }

        public Builder setIntervalMillis(long intervalMillis) {
            mRequest.mIntervalMillis = intervalMillis;
            if (mRequest.mMinUpdateIntervalMillis == 0
                    || mRequest.mMinUpdateIntervalMillis > intervalMillis) {
                mRequest.mMinUpdateIntervalMillis = intervalMillis;
            }
            return this;
        }

        public Builder setMinUpdateIntervalMillis(long minUpdateIntervalMillis) {
            mRequest.mMinUpdateIntervalMillis = minUpdateIntervalMillis;
            return this;
        }

        public Builder setMaxUpdateDelayMillis(long maxUpdateDelayMillis) {
            mRequest.mMaxUpdateDelayMillis = maxUpdateDelayMillis;
            return this;
        }

        public Builder setMinUpdateDistanceMeters(float minUpdateDistanceMeters) {
            mRequest.mMinUpdateDistanceMeters = minUpdateDistanceMeters;
            return this;
        }

        public Builder setMaxUpdates(int maxUpdates) {
            mRequest.mMaxUpdates = maxUpdates;
            return this;
        }

        public Builder setDurationMillis(long durationMillis) {
            mRequest.mDurationMillis = durationMillis;
            return this;
        }

        public Builder setQuality(int quality) {
            mRequest.mQuality = quality;
            return this;
        }

        public LocationRequest build() {
            return mRequest;
        }
    }
}
