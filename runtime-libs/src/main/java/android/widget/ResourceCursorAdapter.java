package android.widget;

import android.content.Context;
import android.database.Cursor;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;

/** Inflates cursor rows from a layout resource. */
public abstract class ResourceCursorAdapter extends CursorAdapter {
    private int mDropDownLayout;
    private int mLayout;
    private LayoutInflater mInflater;
    private android.content.res.Resources.Theme mDropDownTheme;

    public ResourceCursorAdapter(Context context, int layout, Cursor c) {
        super(context, c);
        init(context, layout, layout);
    }

    public ResourceCursorAdapter(Context context, int layout, Cursor c, boolean autoRequery) {
        super(context, c, autoRequery);
        init(context, layout, layout);
    }

    public ResourceCursorAdapter(Context context, int layout, Cursor c, int flags) {
        super(context, c, flags);
        init(context, layout, layout);
    }

    private void init(Context context, int layout, int dropdownLayout) {
        mLayout = layout;
        mDropDownLayout = dropdownLayout;
        mInflater = LayoutInflater.from(context);
    }

    public View newView(Context context, Cursor cursor, ViewGroup parent) {
        return mInflater.inflate(mLayout, parent, false);
    }

    public View newDropDownView(Context context, Cursor cursor, ViewGroup parent) {
        return mInflater.inflate(mDropDownLayout, parent, false);
    }

    public void setViewResource(int layout) { mLayout = layout; }
    public void setDropDownViewResource(int dropDownLayout) { mDropDownLayout = dropDownLayout; }
    public void setDropDownViewTheme(android.content.res.Resources.Theme theme) {
        mDropDownTheme = theme;
    }
    public android.content.res.Resources.Theme getDropDownViewTheme() {
        return mDropDownTheme;
    }
}
