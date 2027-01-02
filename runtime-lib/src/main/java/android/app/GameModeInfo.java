package android.app;

/** android.app.GameModeInfo（AOSP 公开面补齐）。 */
public final class GameModeInfo {
    private final int mActiveGameMode;
    private final int[] mAvailableGameModes;
    private final int[] mOverriddenGameModes;
    private final boolean mDownscalingAllowed;
    private final boolean mFpsOverrideAllowed;

    public GameModeInfo(int activeGameMode, int[] availableGameModes,
                        int[] overriddenGameModes, boolean downscalingAllowed,
                        boolean fpsOverrideAllowed) {
        mActiveGameMode = activeGameMode;
        mAvailableGameModes = availableGameModes != null ? availableGameModes : new int[0];
        mOverriddenGameModes = overriddenGameModes != null ? overriddenGameModes : new int[0];
        mDownscalingAllowed = downscalingAllowed;
        mFpsOverrideAllowed = fpsOverrideAllowed;
    }

    public int getActiveGameMode() {
        return mActiveGameMode;
    }

    public int[] getAvailableGameModes() {
        return mAvailableGameModes;
    }

    public int[] getOverriddenGameModes() {
        return mOverriddenGameModes;
    }

    public GameModeConfiguration getGameModeConfiguration(int gameMode) {
        return null;
    }

    public boolean isDownscalingAllowed() {
        return mDownscalingAllowed;
    }

    public boolean isFpsOverrideAllowed() {
        return mFpsOverrideAllowed;
    }
}
