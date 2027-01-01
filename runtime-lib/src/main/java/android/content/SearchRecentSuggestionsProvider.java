package android.content;

import android.database.Cursor;
import android.net.Uri;

/** AOSP android.content.SearchRecentSuggestionsProvider 兼容实现（基础面）。 */
public class SearchRecentSuggestionsProvider extends ContentProvider {
    public static final int DATABASE_MODE_QUERIES = 1;
    public static final int DATABASE_MODE_2LINES = 2;
    public static final int DATABASE_MODE_QUERIES_2LINES = 3;

    protected String mAuthority;
    protected int mMode;
    protected boolean mTwoLineDisplay;
    protected String[] mSuggestionsProjection;

    protected SearchRecentSuggestionsProvider() {
        this(false);
    }

    protected SearchRecentSuggestionsProvider(boolean twoLine) {
        mTwoLineDisplay = twoLine;
    }

    protected void setupSuggestions(String authority, int mode) {
        if (authority == null || authority.length() == 0) {
            throw new IllegalArgumentException("Vacuous content provider authority");
        }
        mAuthority = authority;
        mMode = mode;
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public String getType(Uri uri) {
        return null;
    }

    @Override
    public Cursor query(Uri uri, String[] projection, String selection,
                        String[] selectionArgs, String sortOrder) {
        return null;
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) {
        return null;
    }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) {
        return 0;
    }

    @Override
    public int update(Uri uri, ContentValues values, String selection,
                      String[] selectionArgs) {
        return 0;
    }
}
