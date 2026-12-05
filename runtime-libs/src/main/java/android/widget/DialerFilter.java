package android.widget;

import android.content.Context;
import android.graphics.Rect;
import android.text.TextWatcher;
import android.util.AttributeSet;
import android.view.KeyEvent;

/** Two-line dialer filter with digits, letters and display mode semantics. */
public class DialerFilter extends RelativeLayout {
    public static final int DIGITS_AND_LETTERS = 1;
    public static final int DIGITS_AND_LETTERS_NO_DIGITS = 2;
    public static final int DIGITS_AND_LETTERS_NO_LETTERS = 3;
    public static final int DIGITS_ONLY = 4;
    public static final int LETTERS_ONLY = 5;

    private EditText mDigits;
    private EditText mLetters;
    private EditText mInput;
    private int mMode = DIGITS_AND_LETTERS;
    private TextWatcher mDigitsWatcher;
    private TextWatcher mLettersWatcher;
    private TextWatcher mFilterWatcher;

    public DialerFilter(Context context) { this(context, null); }
    public DialerFilter(Context context, AttributeSet attrs) {
        super(context, attrs);
        if (attrs == null) buildChildren();
    }

    private void buildChildren() {
        mDigits = new EditText(getContext());
        mLetters = new EditText(getContext());
        mInput = new EditText(getContext());
        mDigits.setSingleLine(true);
        mLetters.setSingleLine(true);
        mInput.setSingleLine(true);
        addView(mInput);
        addView(mLetters);
        addView(mDigits);
        setMode(mMode);
    }

    @Override protected void onFinishInflate() {
        super.onFinishInflate();
        if (getChildCount() >= 3) {
            mInput = (EditText) getChildAt(0);
            mLetters = (EditText) getChildAt(1);
            mDigits = (EditText) getChildAt(2);
        } else buildChildren();
    }

    public void append(String text) {
        mInput.append(text == null ? "" : text);
        mDigits.append(text == null ? "" : text);
        mLetters.append(text == null ? "" : text);
    }
    public void clearText() {
        mInput.setText("");
        mDigits.setText("");
        mLetters.setText("");
    }
    public CharSequence getDigits() { return mDigits == null ? "" : mDigits.getText(); }
    public CharSequence getLetters() { return mLetters == null ? "" : mLetters.getText(); }
    public CharSequence getFilterText() { return mInput == null ? "" : mInput.getText(); }
    public int getMode() { return mMode; }
    public boolean isQwertyKeyboard() { return true; }

    public void setMode(int mode) {
        int old = mMode;
        mMode = mode;
        onModeChange(old, mode);
        invalidate();
    }

    protected void onModeChange(int oldMode, int newMode) {
        if (mInput == null) return;
        mInput.setVisibility(newMode == DIGITS_ONLY || newMode == LETTERS_ONLY
                ? GONE : VISIBLE);
        mDigits.setVisibility(newMode == LETTERS_ONLY ? GONE : VISIBLE);
        mLetters.setVisibility(newMode == DIGITS_ONLY ? GONE : VISIBLE);
    }

    @Override protected void onFocusChanged(boolean gain, int direction, Rect previouslyFocusedRect) {
        super.onFocusChanged(gain, direction, previouslyFocusedRect);
        if (gain && mInput != null) mInput.requestFocus();
    }

    @Override public boolean onKeyDown(int keyCode, KeyEvent event) {
        return mInput != null && mInput.onKeyDown(keyCode, event);
    }
    @Override public boolean onKeyUp(int keyCode, KeyEvent event) {
        return mInput != null && mInput.onKeyUp(keyCode, event);
    }
    public void setDigitsWatcher(TextWatcher watcher) { mDigitsWatcher = watcher; }
    public void setLettersWatcher(TextWatcher watcher) { mLettersWatcher = watcher; }
    public void setFilterWatcher(TextWatcher watcher) { mFilterWatcher = watcher; }
    public void removeFilterWatcher(TextWatcher watcher) {
        if (mFilterWatcher == watcher) mFilterWatcher = null;
    }
}
