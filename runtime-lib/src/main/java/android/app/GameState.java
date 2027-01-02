package android.app;

/** android.app.GameState（AOSP 公开面补齐）。 */
public final class GameState {
    public static final int MODE_UNKNOWN = 0;
    public static final int MODE_NONE = 1;
    public static final int MODE_GAME = 2;
    public static final int MODE_CONTENT = 3;
    public static final int MODE_LOADING = 4;

    private final boolean mIsLoading;
    private final int mMode;
    private final int mLabel;
    private final int mQuality;

    public GameState(boolean isLoading, int mode) {
        this(isLoading, mode, 0, 0);
    }

    public GameState(boolean isLoading, int mode, int label, int quality) {
        mIsLoading = isLoading;
        mMode = mode;
        mLabel = label;
        mQuality = quality;
    }

    public boolean isLoading() { return mIsLoading; }
    public int getMode() { return mMode; }
    public int getLabel() { return mLabel; }
    public int getQuality() { return mQuality; }
}
