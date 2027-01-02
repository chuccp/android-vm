package android.app;

/**
 * android.app.StatusBarManager（AOSP 公开面补齐）。
 *
 * <p>Guest 内系统服务桥：提供状态栏状态查询与常见控制入口。无宿主状态栏
 * 能力时按 AOSP 默认语义返回安全值（不抛异常、不改变窗口状态）。
 */
public final class StatusBarManager {
    public static final int DISABLE_EXPAND = 0x00010000;
    public static final int DISABLE_NOTIFICATION_ICONS = 0x00020000;
    public static final int DISABLE_NOTIFICATION_ALERTS = 0x00040000;
    public static final int DISABLE_NOTIFICATION_TICKER = 0x00080000;
    public static final int DISABLE_SYSTEM_INFO = 0x00100000;
    public static final int DISABLE_HOME = 0x00200000;
    public static final int DISABLE_RECENT = 0x01000000;
    public static final int DISABLE_BACK = 0x00400000;
    public static final int DISABLE_CLOCK = 0x00800000;
    public static final int DISABLE_SEARCH = 0x02000000;
    public static final int DISABLE_NAVIGATION = 0x02000000;

    private static final StatusBarManager sInstance = new StatusBarManager();

    StatusBarManager() {
    }

    public static StatusBarManager getInstance() {
        return sInstance;
    }

    public boolean canLaunchCaptureContentActivityForNote(Activity activity) {
        return true;
    }

    public void disable(int what) {
    }

    public void disable2(int what) {
    }

    public void expandNotificationsPanel() {
    }

    public void collapsePanels() {
    }

    public void expandSettingsPanel() {
    }

    public boolean isNotificationsEnabled() {
        return true;
    }

    public void registerStatusBar() {
    }

    public int getStatusBarColor() {
        return 0;
    }
}
