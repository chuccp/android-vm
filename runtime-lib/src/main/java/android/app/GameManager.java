package android.app;

/**
 * android.app.GameManager（AOSP 公开面补齐）。
 *
 * <p>Guest 侧无宿主游戏模式服务：设备不支持游戏模式，查询返回未支持/默认值。
 */
public final class GameManager {
    public static final int GAME_MODE_UNSUPPORTED = 0;
    public static final int GAME_MODE_STANDARD = 1;
    public static final int GAME_MODE_PERFORMANCE = 2;
    public static final int GAME_MODE_BATTERY = 3;
    public static final int GAME_MODE_CUSTOM = 4;

    private static final GameManager sInstance = new GameManager();

    GameManager() {
    }

    public static GameManager getInstance() {
        return sInstance;
    }

    public int getGameMode() {
        return GAME_MODE_UNSUPPORTED;
    }

    public int getGameMode(String packageName) {
        return GAME_MODE_UNSUPPORTED;
    }

    public GameModeInfo getGameModeInfo(String packageName) {
        return null;
    }

    public boolean isAngleEnabled(String packageName) {
        return false;
    }

    public void setGameMode(String packageName, int gameMode) {
    }

    public void setGameState(GameState gameState) {
    }

    public void updateCustomGameModeConfiguration(String packageName,
                                                  GameModeConfiguration configuration) {
    }
}
