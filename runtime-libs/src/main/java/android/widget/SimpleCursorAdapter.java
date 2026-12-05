package android.widget;

import android.content.Context;
import android.database.Cursor;
import android.view.View;

/** Maps cursor columns to text and image views. */
public class SimpleCursorAdapter extends ResourceCursorAdapter {
    public interface ViewBinder {
        boolean setViewValue(View view, Cursor cursor, int columnIndex);
    }

    public interface CursorToStringConverter {
        CharSequence convertToString(Cursor cursor);
    }

    private String[] mFrom;
    private int[] mTo;
    private ViewBinder mViewBinder;
    private int mStringConversionColumn = -1;
    private CursorToStringConverter mCursorToStringConverter;

    public SimpleCursorAdapter(Context context, int layout, Cursor c,
                               String[] from, int[] to) {
        super(context, layout, c);
        mFrom = from;
        mTo = to;
    }

    public SimpleCursorAdapter(Context context, int layout, Cursor c,
                               String[] from, int[] to, int flags) {
        super(context, layout, c, flags);
        mFrom = from;
        mTo = to;
    }

    public void bindView(View view, Context context, Cursor cursor) {
        ViewBinder binder = mViewBinder;
        for (int i = 0; i < mTo.length; i++) {
            View child = view.findViewById(mTo[i]);
            if (child == null) continue;
            int column = cursor.getColumnIndex(mFrom[i]);
            String value = column < 0 ? null : cursor.getString(column);
            if (binder != null && binder.setViewValue(child, cursor, column)) continue;
            if (child instanceof TextView) setViewText((TextView) child, value);
            else if (child instanceof ImageView) setViewImage((ImageView) child, value);
        }
    }

    public void setViewImage(ImageView view, String value) {
        if (value == null) view.setImageDrawable(null);
        else {
            try { view.setImageResource(Integer.parseInt(value)); }
            catch (NumberFormatException ignored) { view.setImageURI(android.net.Uri.parse(value)); }
        }
    }

    public void setViewText(TextView view, String text) { view.setText(text); }

    public CharSequence convertToString(Cursor cursor) {
        if (mCursorToStringConverter != null) {
            return mCursorToStringConverter.convertToString(cursor);
        }
        if (mStringConversionColumn >= 0) return cursor.getString(mStringConversionColumn);
        return super.convertToString(cursor);
    }

    public void changeCursorAndColumns(Cursor c, String[] from, int[] to) {
        mFrom = from;
        mTo = to;
        changeCursor(c);
    }

    public ViewBinder getViewBinder() { return mViewBinder; }
    public void setViewBinder(ViewBinder binder) { mViewBinder = binder; }
    @Override public Cursor swapCursor(Cursor newCursor) {
        return super.swapCursor(newCursor);
    }
    public CursorToStringConverter getCursorToStringConverter() {
        return mCursorToStringConverter;
    }
    public void setCursorToStringConverter(CursorToStringConverter converter) {
        mCursorToStringConverter = converter;
    }
    public int getStringConversionColumn() { return mStringConversionColumn; }
    public void setStringConversionColumn(int column) { mStringConversionColumn = column; }
}
