package android.widget;

import android.database.Cursor;
import android.database.DataSetObserver;

import java.util.ArrayList;

/** Builds section offsets from a cursor column and an alphabet. */
public class AlphabetIndexer extends DataSetObserver implements SectionIndexer {
    protected CharSequence mAlphabet;
    protected int mColumnIndex;
    protected Cursor mDataCursor;
    private Object[] mSections;
    private int[] mPositions;
    private int mLastPosition = -1;

    public AlphabetIndexer(Cursor cursor, int sortedColumnIndex, CharSequence alphabet) {
        mDataCursor = cursor;
        mColumnIndex = sortedColumnIndex;
        mAlphabet = alphabet == null ? "" : alphabet;
        if (mDataCursor != null) mDataCursor.registerDataSetObserver(this);
        buildSections();
    }

    protected int compare(String word, String letter) {
        if (word == null || word.isEmpty()) return letter == null || letter.isEmpty() ? 0 : -1;
        if (letter == null || letter.isEmpty()) return 1;
        return Character.toLowerCase(word.charAt(0))
                - Character.toLowerCase(letter.charAt(0));
    }

    public Object[] getSections() {
        if (mSections == null) buildSections();
        return mSections;
    }

    public int getPositionForSection(int sectionIndex) {
        if (mPositions == null) buildSections();
        if (sectionIndex <= 0) return 0;
        if (sectionIndex >= mPositions.length) return mDataCursor == null ? 0 : mDataCursor.getCount();
        return mPositions[sectionIndex];
    }

    public int getSectionForPosition(int position) {
        if (mPositions == null || mPositions.length == 0) return 0;
        int low = 0;
        int high = mPositions.length - 1;
        while (low <= high) {
            int mid = (low + high) >>> 1;
            if (mPositions[mid] <= position) low = mid + 1;
            else high = mid - 1;
        }
        return Math.max(0, Math.min(mPositions.length - 1, high));
    }

    @Override public void onChanged() { buildSections(); }
    @Override public void onInvalidated() { mSections = new Object[0]; mPositions = new int[0]; }

    public void setCursor(Cursor cursor) {
        if (mDataCursor != null) mDataCursor.unregisterDataSetObserver(this);
        mDataCursor = cursor;
        if (mDataCursor != null) mDataCursor.registerDataSetObserver(this);
        buildSections();
    }

    private void buildSections() {
        int alphabetCount = mAlphabet.length();
        mSections = new Object[alphabetCount];
        mPositions = new int[alphabetCount];
        for (int i = 0; i < alphabetCount; i++) {
            mSections[i] = String.valueOf(mAlphabet.charAt(i));
            mPositions[i] = -1;
        }
        if (mDataCursor == null || alphabetCount == 0) return;
        int count = mDataCursor.getCount();
        int section = 0;
        for (int position = 0; position < count && section < alphabetCount; position++) {
            mDataCursor.moveToPosition(position);
            String word = mDataCursor.getString(mColumnIndex);
            while (section < alphabetCount) {
                String letter = String.valueOf(mAlphabet.charAt(section));
                int cmp = compare(word, letter);
                if (cmp == 0) {
                    if (mPositions[section] < 0) mPositions[section] = position;
                    break;
                }
                if (cmp > 0) {
                    if (mPositions[section] < 0) mPositions[section] = position;
                    section++;
                } else {
                    break;
                }
            }
        }
        int next = count;
        for (int i = alphabetCount - 1; i >= 0; i--) {
            if (mPositions[i] < 0) mPositions[i] = next;
            else next = mPositions[i];
        }
    }
}
