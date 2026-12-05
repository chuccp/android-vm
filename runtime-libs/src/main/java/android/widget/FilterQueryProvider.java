package android.widget;

import android.database.Cursor;

/** Supplies a filtered cursor for filterable adapters. */
public interface FilterQueryProvider {
    Cursor runQuery(CharSequence constraint);
}
