package android.widget;

/*
 * Copyright (C) 2006 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.text.Editable;
import android.text.InputFilter;
import android.text.SpannableStringBuilder;
import android.text.TextPaint;
import android.text.TextUtils$TruncateAt;
import android.text.TextWatcher;
import android.util.AttributeSet;
import android.util.TypedValue;
import android.view.View;

import java.util.ArrayList;

/**
 * Guest-side TextView semantics.
 *
 * <p>The VM only projects observable view state. Text storage, watcher dispatch,
 * input type, size conversion and selection are ordinary guest Java state.
 */
public class TextView extends View {
    protected CharSequence mText;
    protected float mTextSize = 30.0f;
    protected int mTextColor = 0xFF000000;
    protected int mGravity;
    protected TextPaint mTextPaint = new TextPaint();
    protected int mInputType;
    protected int mMaxLines = Integer.MAX_VALUE;
    protected TextUtils$TruncateAt mEllipsize;
    private float mTextScaleX = 1.0f;
    private float mLineSpacingExtra;
    private float mLineSpacingMultiplier = 1.0f;
    private boolean mIncludeFontPadding = true;
    private float mLetterSpacing;
    private boolean mAllCaps;

    private final ArrayList<TextWatcher> mTextWatchers = new ArrayList<>();
    private InputFilter[] mFilters = new InputFilter[0];
    private int mSelectionStart;
    private int mSelectionEnd;
    private CharSequence mHint;

    public TextView(Context context) {
        super(context);
    }

    public TextView(Context context, AttributeSet attrs) {
        this(context);
    }

    public TextView(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    public CharSequence getText() {
        return mText;
    }

    public Editable getEditableText() {
        CharSequence text = mText;
        return text instanceof Editable
                ? (Editable) text
                : new SpannableStringBuilder(text == null ? "" : text);
    }

    public int length() {
        return mText == null ? 0 : mText.length();
    }

    public void setText(CharSequence text) {
        setText(text, TextView$BufferType.NORMAL);
    }

    public void setText(CharSequence text, TextView$BufferType type) {
        if (text == null) text = "";
        for (InputFilter filter : mFilters) {
            CharSequence replacement = filter.filter(
                    text, 0, text.length(), new SpannableStringBuilder(), 0, 0);
            if (replacement != null) text = replacement;
        }

        CharSequence previous = mText;
        int oldLength = previous == null ? 0 : previous.length();
        for (TextWatcher watcher : mTextWatchers) {
            watcher.beforeTextChanged(previous == null ? "" : previous,
                    0, oldLength, text.length());
        }

        if (type == TextView$BufferType.EDITABLE || !mTextWatchers.isEmpty()) {
            text = text instanceof Editable
                    ? text : new SpannableStringBuilder(text);
        }
        mText = text;

        for (TextWatcher watcher : new ArrayList<>(mTextWatchers)) {
            watcher.onTextChanged(text, 0, oldLength, text.length());
            watcher.afterTextChanged(getEditableText());
        }
        mSelectionStart = 0;
        mSelectionEnd = text.length();
    }

    public void setText(int resid) {
        setText(getContext().getResources().getText(resid));
    }

    public void setText(int resid, TextView$BufferType type) {
        setText(resid);
    }

    public void addTextChangedListener(TextWatcher watcher) {
        if (watcher != null && !mTextWatchers.contains(watcher)) {
            mTextWatchers.add(watcher);
        }
    }

    public void removeTextChangedListener(TextWatcher watcher) {
        mTextWatchers.remove(watcher);
    }

    public InputFilter[] getFilters() {
        return mFilters;
    }

    public void setFilters(InputFilter[] filters) {
        mFilters = filters == null ? new InputFilter[0] : filters.clone();
    }

    public int getInputType() {
        return mInputType;
    }

    public void setInputType(int type) {
        mInputType = type;
    }

    public void setGravity(int gravity) {
        mGravity = gravity;
    }

    public int getGravity() {
        return mGravity;
    }

    public void setTextSize(float size) {
        setTextSize(2, size);
    }

    public void setTextSize(int unit, float size) {
        mTextSize = TypedValue.applyDimension(
                unit, size, getResources().getDisplayMetrics());
        mTextPaint.setTextSize(mTextSize);
        requestLayout();
        invalidate();
    }

    public float getTextSize() {
        return mTextSize;
    }

    public void setTextColor(int color) {
        mTextColor = color;
        mTextPaint.setColor(color);
        invalidate();
    }

    public int getCurrentTextColor() {
        return mTextColor;
    }

    public int getMaxLines() {
        return mMaxLines;
    }

    public void setMaxLines(int maxLines) {
        mMaxLines = maxLines;
    }

    public void setLines(int lines) {
        mMaxLines = lines;
    }

    public void setMinLines(int minLines) {
    }

    public void setSingleLine() {
        mMaxLines = 1;
    }

    public void setSingleLine(boolean singleLine) {
        mMaxLines = singleLine ? 1 : Integer.MAX_VALUE;
    }

    public TextUtils$TruncateAt getEllipsize() {
        return mEllipsize;
    }

    public void setEllipsize(TextUtils$TruncateAt where) {
        mEllipsize = where;
    }

    public CharSequence getHint() {
        return mHint;
    }

    public void setHint(CharSequence hint) {
        mHint = hint;
    }

    public void setHint(int resid) {
        mHint = getContext().getResources().getText(resid);
    }

    public TextPaint getPaint() {
        return mTextPaint;
    }

    public void setTypeface(Typeface tf) {
        mTextPaint.setTypeface(tf);
        requestLayout();
        invalidate();
    }

    public Typeface getTypeface() {
        return mTextPaint.getTypeface();
    }

    public void setTextScaleX(float size) {
        mTextScaleX = size;
        mTextPaint.setTextScaleX(size);
        requestLayout();
        invalidate();
    }

    public float getTextScaleX() {
        return mTextScaleX;
    }

    public void setLineSpacing(float add, float mult) {
        mLineSpacingExtra = add;
        mLineSpacingMultiplier = mult;
        requestLayout();
        invalidate();
    }

    public float getLineSpacingExtra() {
        return mLineSpacingExtra;
    }

    public float getLineSpacingMultiplier() {
        return mLineSpacingMultiplier;
    }

    public void setIncludeFontPadding(boolean includeFontPadding) {
        mIncludeFontPadding = includeFontPadding;
        requestLayout();
        invalidate();
    }

    public boolean getIncludeFontPadding() {
        return mIncludeFontPadding;
    }

    public void setLetterSpacing(float letterSpacing) {
        mLetterSpacing = letterSpacing;
        mTextPaint.setLetterSpacing(letterSpacing);
        requestLayout();
        invalidate();
    }

    public float getLetterSpacing() {
        return mLetterSpacing;
    }

    public void setAllCaps(boolean allCaps) {
        mAllCaps = allCaps;
        invalidate();
    }

    public boolean isAllCaps() {
        return mAllCaps;
    }

    public void setSelection(int index) {
        setSelection(index, index);
    }

    public void setSelection(int start, int stop) {
        mSelectionStart = start;
        mSelectionEnd = stop;
    }

    public int getSelectionStart() {
        return mSelectionStart;
    }

    public int getSelectionEnd() {
        return mSelectionEnd;
    }

    public void append(CharSequence text) {
        if (text == null) return;
        setText((mText == null ? "" : mText.toString()) + text);
    }

    public void setCompoundDrawables(Drawable left, Drawable top, Drawable right,
                                     Drawable bottom) {
    }

    public void setCompoundDrawablesWithIntrinsicBounds(
            int left, int top, int right, int bottom) {
    }
}
