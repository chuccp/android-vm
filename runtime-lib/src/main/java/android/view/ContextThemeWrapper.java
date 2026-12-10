package android.view;

import android.content.Context;

/** Platform package variant of ContextThemeWrapper used by Activity. */
public class ContextThemeWrapper extends android.content.ContextThemeWrapper {
    public ContextThemeWrapper() {
        super();
    }

    public ContextThemeWrapper(Context base) {
        super(base);
    }

    public ContextThemeWrapper(Context base, int themeResource) {
        super(base, themeResource);
    }
}
