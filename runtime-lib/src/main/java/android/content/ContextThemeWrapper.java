package android.content;

/** Theme-aware ContextWrapper used as the Activity superclass. */
public class ContextThemeWrapper extends ContextWrapper {
    private int mThemeResource;

    public ContextThemeWrapper() {
        super();
    }

    public ContextThemeWrapper(Context base) {
        super(base);
    }

    public ContextThemeWrapper(Context base, int themeResource) {
        super(base);
        mThemeResource = themeResource;
    }

    public void setTheme(int themeResource) {
        mThemeResource = themeResource;
    }

    public int getThemeResId() {
        return mThemeResource;
    }
}
