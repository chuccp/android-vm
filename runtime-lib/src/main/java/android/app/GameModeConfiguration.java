package android.app;

/** android.app.GameModeConfiguration（AOSP 公开面补齐）。 */
public final class GameModeConfiguration {
    private final int mFpsOverride;
    private final float mScalingFactor;

    private GameModeConfiguration(int fpsOverride, float scalingFactor) {
        mFpsOverride = fpsOverride;
        mScalingFactor = scalingFactor;
    }

    public int getFpsOverride() {
        return mFpsOverride;
    }

    public float getScalingFactor() {
        return mScalingFactor;
    }

    public static final class Builder {
        private int mFpsOverride = 0;
        private float mScalingFactor = 1.0f;

        public Builder() {
        }

        public Builder(GameModeConfiguration configuration) {
            if (configuration != null) {
                mFpsOverride = configuration.mFpsOverride;
                mScalingFactor = configuration.mScalingFactor;
            }
        }

        public Builder setFpsOverride(int fpsOverride) {
            mFpsOverride = fpsOverride;
            return this;
        }

        public Builder setScalingFactor(float scalingFactor) {
            mScalingFactor = scalingFactor;
            return this;
        }

        public GameModeConfiguration build() {
            return new GameModeConfiguration(mFpsOverride, mScalingFactor);
        }
    }
}
