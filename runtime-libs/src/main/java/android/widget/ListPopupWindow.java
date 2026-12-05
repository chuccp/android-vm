package android.widget;

import android.content.Context;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.View;
import android.view.KeyEvent;

/** Wrap-content list popup anchored to a view. */
public class ListPopupWindow {
    public static final int INPUT_METHOD_FROM_FOCUSABLE = PopupWindow.INPUT_METHOD_FROM_FOCUSABLE;
    public static final int INPUT_METHOD_NEEDED = PopupWindow.INPUT_METHOD_NEEDED;
    public static final int INPUT_METHOD_NOT_NEEDED = PopupWindow.INPUT_METHOD_NOT_NEEDED;
    public static final int MATCH_PARENT = -1;
    public static final int WRAP_CONTENT = -2;
    public static final int POSITION_PROMPT_ABOVE = 0;
    public static final int POSITION_PROMPT_BELOW = 1;

    private final Context mContext;
    private final ListView mListView;
    private final PopupWindow mPopup;
    private ListAdapter mAdapter;
    private View mAnchorView;
    private int mWidth = WRAP_CONTENT;
    private int mHeight = WRAP_CONTENT;
    private int mHorizontalOffset;
    private int mVerticalOffset;
    private int mPromptPosition = POSITION_PROMPT_BELOW;
    private int mInputMethodMode = INPUT_METHOD_FROM_FOCUSABLE;
    private int mSoftInputMode;
    private View mPromptView;
    private Drawable mListSelector;
    private Rect mEpicenterBounds;
    private int mDropDownGravity = android.view.Gravity.START;
    private PopupWindow.OnDismissListener mDismissListener;

    public ListPopupWindow(Context context) {
        this(context, null, 0);
    }

    public ListPopupWindow(Context context, AttributeSet attrs) {
        this(context, attrs, 0);
    }

    public ListPopupWindow(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }

    public ListPopupWindow(Context context, AttributeSet attrs, int defStyleAttr,
                           int defStyleRes) {
        mContext = context;
        mListView = new ListView(context);
        mListView.setAdapter(new ArrayAdapter<String>(context,
                android.R.layout.simple_list_item_1, new String[0]));
        mPopup = new PopupWindow(mListView, mWidth, mHeight);
        mPopup.setOnDismissListener(new PopupWindow.OnDismissListener() {
            @Override public void onDismiss() {
                if (mDismissListener != null) mDismissListener.onDismiss();
            }
        });
    }

    public void setAdapter(ListAdapter adapter) {
        mAdapter = adapter;
        mListView.setAdapter(adapter);
    }
    public ListView getListView() { return mListView; }
    public void setAnchorView(View anchor) { mAnchorView = anchor; }
    public View getAnchorView() { return mAnchorView; }
    public void setContentWidth(int width) { mWidth = width; }
    public void setWidth(int width) { mWidth = width; mPopup.setWidth(width); }
    public int getWidth() { return mWidth; }
    public void setHeight(int height) { mHeight = height; mPopup.setHeight(height); }
    public int getHeight() { return mHeight; }
    public void setHorizontalOffset(int offset) { mHorizontalOffset = offset; }
    public int getHorizontalOffset() { return mHorizontalOffset; }
    public void setVerticalOffset(int offset) { mVerticalOffset = offset; }
    public int getVerticalOffset() { return mVerticalOffset; }
    public void setBackgroundDrawable(Drawable drawable) { mPopup.setBackgroundDrawable(drawable); }
    public Drawable getBackground() { return mPopup.getBackground(); }
    public void setAnimationStyle(int style) { mPopup.setAnimationStyle(style); }
    public int getAnimationStyle() { return mPopup.getAnimationStyle(); }
    public void setModal(boolean modal) { mPopup.setFocusable(modal); }
    public boolean isModal() { return mPopup.isFocusable(); }
    public void setInputMethodMode(int mode) { mInputMethodMode = mode; }
    public int getInputMethodMode() { return mInputMethodMode; }
    public void setSoftInputMode(int mode) { mSoftInputMode = mode; }
    public int getSoftInputMode() { return mSoftInputMode; }
    public void setPromptPosition(int position) { mPromptPosition = position; }
    public int getPromptPosition() { return mPromptPosition; }
    public void setPromptView(View prompt) { mPromptView = prompt; }
    public void setListSelector(Drawable selector) {
        mListSelector = selector;
    }
    public void setOnItemClickListener(AdapterView.OnItemClickListener listener) {
        mListView.setOnItemClickListener(listener);
    }
    public void setOnItemSelectedListener(AdapterView.OnItemSelectedListener listener) {
        mListView.setOnItemSelectedListener(listener);
    }
    public void setOnDismissListener(PopupWindow.OnDismissListener listener) {
        mDismissListener = listener;
    }
    public void setSelection(int position) { mListView.setSelection(position); }
    public int getSelectedItemPosition() { return mListView.getSelectedItemPosition(); }
    public long getSelectedItemId() { return mListView.getSelectedItemId(); }
    public Object getSelectedItem() { return mListView.getSelectedItem(); }
    public View getSelectedView() { return mListView.getSelectedView(); }
    public void clearListSelection() { mListView.setSelection(-1); }
    public void setEpicenterBounds(Rect bounds) {
        mEpicenterBounds = bounds == null ? null : new Rect(bounds);
    }
    public Rect getEpicenterBounds() {
        return mEpicenterBounds == null ? null : new Rect(mEpicenterBounds);
    }
    public void setDropDownGravity(int gravity) { mDropDownGravity = gravity; }
    public void setWindowLayoutType(int type) { mPopup.setWindowLayoutType(type); }
    public boolean isInputMethodNotNeeded() {
        return mInputMethodMode == INPUT_METHOD_NOT_NEEDED;
    }
    public boolean isShowing() { return mPopup.isShowing(); }

    public void show() {
        if (mAnchorView == null || mPopup.isShowing()) return;
        mPopup.showAsDropDown(mAnchorView, mHorizontalOffset, mVerticalOffset);
    }

    public void postShow() {
        mListView.post(new Runnable() {
            @Override public void run() { show(); }
        });
    }

    public void dismiss() { mPopup.dismiss(); }

    public boolean performItemClick(int position) {
        if (mAdapter == null || position < 0 || position >= mAdapter.getCount()) return false;
        View child = mListView.getChildAt(position);
        return mListView.performItemClick(child, position, mAdapter.getItemId(position));
    }

    public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_BACK && mPopup.isShowing()) {
            dismiss();
            return true;
        }
        return false;
    }
    public boolean onKeyUp(int keyCode, KeyEvent event) { return false; }
    public boolean onKeyPreIme(int keyCode, KeyEvent event) {
        return onKeyDown(keyCode, event);
    }
    public View.OnTouchListener createDragToOpenListener(View src) { return null; }
}
