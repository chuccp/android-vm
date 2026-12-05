package android.widget;

import android.content.res.Resources;

/** Spinner adapter with an explicit dropdown theme. */
public interface ThemedSpinnerAdapter extends SpinnerAdapter {
    Resources.Theme getDropDownViewTheme();
    void setDropDownViewTheme(Resources.Theme theme);
}
