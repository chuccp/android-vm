package android.view;

/** AOSP WindowManagerGlobal 公开面最小实现（窗口根查询/关闭）。 */
public final class WindowManagerGlobal {
    private static final WindowManagerGlobal INSTANCE = new WindowManagerGlobal();

    public static WindowManagerGlobal getInstance() {
        return INSTANCE;
    }

    public static void closeAll() {}

    public String[] getViewRootNames() {
        return new String[0];
    }

    public View getRootView(String name) {
        return null;
    }

    private WindowManagerGlobal() {}
}
