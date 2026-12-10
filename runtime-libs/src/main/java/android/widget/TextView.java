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
import android.graphics.Canvas;
import android.graphics.Paint;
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
import android.view.Gravity;
import android.view.View;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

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
    protected int mMinLines = 0;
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
    private Drawable mDrawableLeft;
    private Drawable mDrawableTop;
    private Drawable mDrawableRight;
    private Drawable mDrawableBottom;
    private int mCompoundDrawablePadding;
    private final ArrayList<String> mLines = new ArrayList<>();

    public TextView(Context context) {
        super(context);
        mTextPaint.setTextSize(mTextSize);
        mTextPaint.setColor(mTextColor);
    }

    public TextView(Context context, AttributeSet attrs) {
        this(context);
    }

    public TextView(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        int horizontalPadding = getCompoundPaddingLeft() + getCompoundPaddingRight();
        int verticalPadding = getCompoundPaddingTop() + getCompoundPaddingBottom();
        int availableWidth = widthMode == MeasureSpec.UNSPECIFIED
                ? 0 : Math.max(0, widthSize - horizontalPadding);
        buildLines(availableWidth);

        int lineHeight = getLineHeight();
        int textHeight = mLines.isEmpty() ? 0 : mLines.size() * lineHeight;
        int textWidth = 0;
        for (String line : mLines) {
            textWidth = Math.max(textWidth, (int) Math.ceil(mTextPaint.measureText(line)));
        }
        int desiredWidth = Math.max(textWidth + horizontalPadding,
                getSuggestedMinimumWidth());
        int desiredHeight = Math.max(textHeight + verticalPadding,
                getSuggestedMinimumHeight());
        if (heightMode == MeasureSpec.EXACTLY) desiredHeight = heightSize;
        setMeasuredDimension(
                resolveSizeAndState(desiredWidth, widthMeasureSpec, 0),
                resolveSizeAndState(desiredHeight, heightMeasureSpec, 0));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        drawCompoundDrawables(canvas);
        if (mLines.isEmpty()) return;
        Paint.FontMetricsInt metrics = mTextPaint.getFontMetricsInt();
        int lineHeight = getLineHeight();
        int contentHeight = mLines.size() * lineHeight;
        int top = getCompoundPaddingTop();
        int availableHeight = getHeight() - getCompoundPaddingTop() - getCompoundPaddingBottom();
        int verticalGravity = mGravity & Gravity.VERTICAL_GRAVITY_MASK;
        if (verticalGravity == Gravity.CENTER_VERTICAL
                || (mGravity & Gravity.CENTER) == Gravity.CENTER) {
            top += Math.max(0, (availableHeight - contentHeight) / 2);
        } else if (verticalGravity == Gravity.BOTTOM) {
            top += Math.max(0, availableHeight - contentHeight);
        }
        int baseline = top - metrics.ascent;
        for (int i = 0; i < mLines.size(); i++) {
            String line = mLines.get(i);
            float lineWidth = mTextPaint.measureText(line);
            int left = getCompoundPaddingLeft();
            int availableWidth = getWidth() - getCompoundPaddingLeft()
                    - getCompoundPaddingRight();
            int horizontalGravity = mGravity & Gravity.HORIZONTAL_GRAVITY_MASK;
            if (horizontalGravity == Gravity.CENTER_HORIZONTAL
                    || (mGravity & Gravity.CENTER) == Gravity.CENTER) {
                left += Math.max(0, (availableWidth - lineWidth) / 2f);
            } else if (horizontalGravity == Gravity.RIGHT) {
                left += Math.max(0, availableWidth - lineWidth);
            }
            canvas.drawText(line, left, baseline + i * lineHeight, mTextPaint);
        }
    }

    private void drawCompoundDrawables(Canvas canvas) {
        int left = getPaddingLeft();
        int top = getPaddingTop();
        int right = getWidth() - getPaddingRight();
        int bottom = getHeight() - getPaddingBottom();
        if (mDrawableLeft != null) {
            int width = mDrawableLeft.getIntrinsicWidth();
            int height = mDrawableLeft.getIntrinsicHeight();
            int drawTop = top + Math.max(0, (bottom - top - height) / 2);
            mDrawableLeft.setBounds(left, drawTop, left + width, drawTop + height);
            mDrawableLeft.draw(canvas);
        }
        if (mDrawableRight != null) {
            int width = mDrawableRight.getIntrinsicWidth();
            int height = mDrawableRight.getIntrinsicHeight();
            int drawTop = top + Math.max(0, (bottom - top - height) / 2);
            mDrawableRight.setBounds(right - width, drawTop, right, drawTop + height);
            mDrawableRight.draw(canvas);
        }
        if (mDrawableTop != null) {
            int width = mDrawableTop.getIntrinsicWidth();
            int height = mDrawableTop.getIntrinsicHeight();
            int drawLeft = left + Math.max(0, (right - left - width) / 2);
            mDrawableTop.setBounds(drawLeft, top, drawLeft + width, top + height);
            mDrawableTop.draw(canvas);
        }
        if (mDrawableBottom != null) {
            int width = mDrawableBottom.getIntrinsicWidth();
            int height = mDrawableBottom.getIntrinsicHeight();
            int drawLeft = left + Math.max(0, (right - left - width) / 2);
            mDrawableBottom.setBounds(drawLeft, bottom - height,
                    drawLeft + width, bottom);
            mDrawableBottom.draw(canvas);
        }
    }

    private void buildLines(int maxWidth) {
        mLines.clear();
        CharSequence source = mText == null || mText.length() == 0 ? mHint : mText;
        if (source == null) return;
        String text = source.toString().replace("\r\n", "\n").replace('\r', '\n');
        if (mAllCaps) text = text.toUpperCase(Locale.getDefault());
        String[] paragraphs = text.split("\n", -1);
        for (String paragraph : paragraphs) {
            if (paragraph.length() == 0) {
                mLines.add("");
                continue;
            }
            if (maxWidth <= 0) {
                mLines.add(paragraph);
                continue;
            }
            int start = 0;
            while (start < paragraph.length()) {
                float[] measured = new float[1];
                int count = mTextPaint.breakText(paragraph, start, paragraph.length(),
                        true, maxWidth, measured);
                if (count <= 0) count = 1;
                mLines.add(paragraph.substring(start, start + count));
                start += count;
            }
        }
        if (mMaxLines > 0 && mLines.size() > mMaxLines) {
            mLines.subList(mMaxLines, mLines.size()).clear();
            if (mEllipsize != null && !mLines.isEmpty() && maxWidth > 0) {
                int last = mLines.size() - 1;
                String line = mLines.get(last);
                while (!line.isEmpty()
                        && mTextPaint.measureText(line + "…") > maxWidth) {
                    line = line.substring(0, line.length() - 1);
                }
                mLines.set(last, line + "…");
            }
        }
        while (mLines.size() < Math.max(1, mMinLines)) mLines.add("");
    }

    public int getLineCount() {
        return mLines.size();
    }

    public int getLineHeight() {
        Paint.FontMetricsInt metrics = mTextPaint.getFontMetricsInt();
        float base = mIncludeFontPadding ? metrics.bottom - metrics.top
                : metrics.descent - metrics.ascent;
        return Math.max(1, Math.round(base * mLineSpacingMultiplier + mLineSpacingExtra));
    }

    public int getBaseline() {
        Paint.FontMetricsInt metrics = mTextPaint.getFontMetricsInt();
        return getCompoundPaddingTop() - metrics.ascent;
    }

    public float getTextWidths(String text, float[] widths) {
        return getPaint().measureText(text);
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
        requestLayout();
        invalidate();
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
        requestLayout();
        invalidate();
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
        requestLayout();
    }

    public void setLines(int lines) {
        mMaxLines = lines;
        mMinLines = lines;
        requestLayout();
    }

    public void setMinLines(int minLines) {
        mMinLines = Math.max(0, minLines);
        requestLayout();
    }

    public void setSingleLine() {
        mMaxLines = 1;
        requestLayout();
    }

    public void setSingleLine(boolean singleLine) {
        mMaxLines = singleLine ? 1 : Integer.MAX_VALUE;
        requestLayout();
    }

    public TextUtils$TruncateAt getEllipsize() {
        return mEllipsize;
    }

    public void setEllipsize(TextUtils$TruncateAt where) {
        mEllipsize = where;
        requestLayout();
    }

    public CharSequence getHint() {
        return mHint;
    }

    public void setHint(CharSequence hint) {
        mHint = hint;
        requestLayout();
        invalidate();
    }

    public void setHint(int resid) {
        setHint(getContext().getResources().getText(resid));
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
        requestLayout();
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
        mDrawableLeft = left;
        mDrawableTop = top;
        mDrawableRight = right;
        mDrawableBottom = bottom;
        requestLayout();
        invalidate();
    }

    public void setCompoundDrawablesWithIntrinsicBounds(
            int left, int top, int right, int bottom) {
        setCompoundDrawables(
                left == 0 ? null : getContext().getDrawable(left),
                top == 0 ? null : getContext().getDrawable(top),
                right == 0 ? null : getContext().getDrawable(right),
                bottom == 0 ? null : getContext().getDrawable(bottom));
    }

    public Drawable[] getCompoundDrawables() {
        return new Drawable[]{mDrawableLeft, mDrawableTop, mDrawableRight, mDrawableBottom};
    }

    public void setCompoundDrawablePadding(int pad) {
        mCompoundDrawablePadding = Math.max(0, pad);
        requestLayout();
    }

    public int getCompoundDrawablePadding() { return mCompoundDrawablePadding; }

    public int getCompoundPaddingLeft() {
        int result = getPaddingLeft();
        if (mDrawableLeft != null) {
            result += mDrawableLeft.getIntrinsicWidth() + mCompoundDrawablePadding;
        }
        return result;
    }

    public int getCompoundPaddingRight() {
        int result = getPaddingRight();
        if (mDrawableRight != null) {
            result += mDrawableRight.getIntrinsicWidth() + mCompoundDrawablePadding;
        }
        return result;
    }

    public int getCompoundPaddingTop() {
        int result = getPaddingTop();
        if (mDrawableTop != null) {
            result += mDrawableTop.getIntrinsicHeight() + mCompoundDrawablePadding;
        }
        return result;
    }

    public int getCompoundPaddingBottom() {
        int result = getPaddingBottom();
        if (mDrawableBottom != null) {
            result += mDrawableBottom.getIntrinsicHeight() + mCompoundDrawablePadding;
        }
        return result;
    }

    public int getExtendedPaddingTop() { return getCompoundPaddingTop(); }
    public int getExtendedPaddingBottom() { return getCompoundPaddingBottom(); }
    public int getTotalPaddingLeft() { return getCompoundPaddingLeft(); }
    public int getTotalPaddingRight() { return getCompoundPaddingRight(); }
    public int getTotalPaddingTop() { return getCompoundPaddingTop(); }
    public int getTotalPaddingBottom() { return getCompoundPaddingBottom(); }

    public void setTextKeepState(CharSequence text) {
        setText(text);
    }

    public void setTextKeepState(CharSequence text, TextView$BufferType type) {
        setText(text, type);
    }
}
