package android.text;

import android.graphics.Paint;

import java.util.ArrayList;

public class Highlights {
    private final ArrayList<Paint> mPaints = new ArrayList<>();
    private final ArrayList<int[]> mRanges = new ArrayList<>();

    public Highlights() {
    }

    public void addHighlight(int[] ranges, Paint paint) {
        mRanges.add(ranges == null ? new int[0] : ranges.clone());
        mPaints.add(paint != null ? new Paint(paint) : new Paint());
    }

    public int getSize() { return mRanges.size(); }

    public Paint getPaint(int index) {
        return index >= 0 && index < mPaints.size() ? mPaints.get(index) : null;
    }

    public int[] getRanges(int index) {
        return index >= 0 && index < mRanges.size()
                ? mRanges.get(index).clone() : null;
    }
}
