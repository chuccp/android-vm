package android.widget;

import android.content.Context;
import android.os.Bundle;
import android.os.Parcelable;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewGroup;
import android.view.autofill.AutofillValue;

/** Shared adapter and selection implementation for Spinner and Gallery. */
public abstract class AbsSpinner extends AdapterView<SpinnerAdapter> {
    private SpinnerAdapter mSpinnerAdapter;
    private int mItemHeight;
    private int mSpinnerSelectedPosition = -1;
    private long mSpinnerSelectedRowId = -1L;

    public AbsSpinner(Context context) { super(context); }
    public AbsSpinner(Context context, AttributeSet attrs) { this(context); }
    public AbsSpinner(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }
    public AbsSpinner(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        this(context);
    }

    @Override public SpinnerAdapter getAdapter() { return mSpinnerAdapter; }

    @Override
    public void setAdapter(SpinnerAdapter adapter) {
        mSpinnerAdapter = adapter;
        super.setAdapter(adapter);
        rebuildChildren();
        mSpinnerSelectedPosition = adapter == null || adapter.getCount() == 0 ? -1 : 0;
        mSpinnerSelectedRowId = mSpinnerSelectedPosition < 0 || adapter == null
                ? -1 : adapter.getItemId(mSpinnerSelectedPosition);
    }

    private void rebuildChildren() {
        removeAllViews();
        if (mSpinnerAdapter == null) return;
        for (int i = 0; i < mSpinnerAdapter.getCount(); i++) {
            View child = mSpinnerAdapter.getView(i, null, this);
            if (child != null) addView(child);
        }
    }

    @Override public int getCount() { return mSpinnerAdapter == null ? 0 : mSpinnerAdapter.getCount(); }
    @Override public int getSelectedItemPosition() { return mSpinnerSelectedPosition; }
    @Override public long getSelectedItemId() { return mSpinnerSelectedRowId; }
    @Override public View getSelectedView() {
        return mSpinnerSelectedPosition >= 0 && mSpinnerSelectedPosition < getChildCount()
                ? getChildAt(mSpinnerSelectedPosition) : null;
    }

    public int pointToPosition(int x, int y) {
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (x >= child.getLeft() && x < child.getRight()
                    && y >= child.getTop() && y < child.getBottom()) return i;
        }
        return -1;
    }

    @Override
    public void setSelection(int position) { setSelection(position, false); }

    public void setSelection(int position, boolean animate) {
        if (mSpinnerAdapter == null || mSpinnerAdapter.getCount() == 0) return;
        mSpinnerSelectedPosition = Math.max(0,
                Math.min(position, mSpinnerAdapter.getCount() - 1));
        mSpinnerSelectedRowId = mSpinnerAdapter.getItemId(mSpinnerSelectedPosition);
        requestLayout();
        invalidate();
        OnItemSelectedListener selectedListener = getOnItemSelectedListener();
        if (selectedListener != null) {
            selectedListener.onItemSelected(this, getSelectedView(),
                    mSpinnerSelectedPosition, mSpinnerSelectedRowId);
        }
    }

    @Override protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = getPaddingLeft() + getPaddingRight();
        int height = getPaddingTop() + getPaddingBottom();
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child.getVisibility() == GONE) continue;
            child.measure(MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED),
                    MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
            width += child.getMeasuredWidth();
            height = Math.max(height, child.getMeasuredHeight() + getPaddingTop()
                    + getPaddingBottom());
            if (this instanceof Gallery) mItemHeight = child.getMeasuredHeight();
        }
        setMeasuredDimension(resolveSize(width, widthMeasureSpec),
                resolveSize(height, heightMeasureSpec));
    }

    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int x = getPaddingLeft();
        int y = getPaddingTop();
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child.getVisibility() == GONE) continue;
            child.layout(x, y, x + child.getMeasuredWidth(),
                    y + child.getMeasuredHeight());
            x += child.getMeasuredWidth();
        }
    }

    @Override protected ViewGroup.LayoutParams generateDefaultLayoutParams() {
        return new ViewGroup.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    @Override public CharSequence getAccessibilityClassName() { return AbsSpinner.class.getName(); }

    @Override public void requestLayout() {
        super.requestLayout();
    }

    @Override public Parcelable onSaveInstanceState() {
        Bundle state = new Bundle();
        state.putParcelable("superState", super.onSaveInstanceState());
        state.putInt("selectedPosition", mSpinnerSelectedPosition);
        state.putLong("selectedRowId", mSpinnerSelectedRowId);
        return state;
    }

    @Override public void onRestoreInstanceState(Parcelable state) {
        if (state instanceof Bundle) {
            Bundle bundle = (Bundle) state;
            mSpinnerSelectedPosition = bundle.getInt("selectedPosition", -1);
            mSpinnerSelectedRowId = bundle.getLong("selectedRowId", -1L);
            super.onRestoreInstanceState(bundle.getParcelable("superState"));
            return;
        }
        super.onRestoreInstanceState(state);
    }

    @Override public int getAutofillType() {
        return 3;  // AutofillManager.AUTOFILL_TYPE_LIST
    }

    @Override public AutofillValue getAutofillValue() {
        return AutofillValue.forList(Math.max(0, mSpinnerSelectedPosition));
    }

    @Override public void autofill(AutofillValue value) {
        if (value != null && value.isList()) setSelection(value.getListValue());
    }
}
