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
import android.content.res.ColorStateList;
import android.graphics.BlendMode;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.os.LocaleList;
import android.os.Parcelable;
import android.text.Editable;
import android.text.Highlights;
import android.text.InputFilter;
import android.text.Layout;
import android.text.PrecomputedText$Params;
import android.text.SpannableStringBuilder;
import android.text.Spannable;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextDirectionHeuristic;
import android.text.TextDirectionHeuristics;
import android.text.TextUtils$TruncateAt;
import android.text.TextWatcher;
import android.text.method.KeyListener;
import android.text.method.MovementMethod;
import android.text.method.TransformationMethod;
import android.text.style.URLSpan;
import android.util.AttributeSet;
import android.util.TypedValue;
import android.view.ContextMenu;
import android.view.ActionMode;
import android.view.ContentInfo;
import android.view.DragEvent;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.PointerIcon;
import android.view.View;
import android.view.accessibility.AccessibilityEvent;
import android.view.autofill.AutofillValue;
import android.view.inputmethod.CompletionInfo;
import android.view.inputmethod.CorrectionInfo;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.ExtractedText;
import android.view.inputmethod.ExtractedTextRequest;
import android.view.inputmethod.InputConnection;
import android.view.textclassifier.TextClassifier;
import android.view.translation.ViewTranslationRequest;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.function.Consumer;

/**
 * Guest-side TextView semantics.
 *
 * <p>The VM only projects observable view state. Text storage, watcher dispatch,
 * input type, size conversion and selection are ordinary guest Java state.
 */
public class TextView extends View {
    public static final int AUTO_SIZE_TEXT_TYPE_NONE = 0;
    public static final int AUTO_SIZE_TEXT_TYPE_UNIFORM = 1;
    public static final int FOCUSED_SEARCH_RESULT_INDEX_NONE = -1;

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
    private float mBaseTextSize = 30.0f;
    private int mTextSizeUnit = TypedValue.COMPLEX_UNIT_SP;
    private int mAutoSizeTextType = AUTO_SIZE_TEXT_TYPE_NONE;
    private int mAutoSizeMinTextSize;
    private int mAutoSizeMaxTextSize;
    private int mAutoSizeStepGranularity;
    private int[] mAutoSizeTextAvailableSizes = new int[0];
    private boolean mElegantTextHeight;
    private boolean mFallbackLineSpacing;
    private boolean mUseBoundsForWidth;
    private boolean mShiftDrawingOffsetForStartOverhang;
    private Paint.FontMetrics mMinimumFontMetrics;
    private boolean mLocalePreferredLineHeightForMinimumUsed;
    private int mBreakStrategy;
    private int mHyphenationFrequency;
    private int mLineBreakStyle;
    private int mLineBreakWordStyle;
    private int mJustificationMode;
    private int mHighlightColor = 0x6633B5E5;
    private float mShadowRadius;
    private float mShadowDx;
    private float mShadowDy;
    private int mShadowColor;
    private int mSearchResultHighlightColor = 0x66FFEB3B;
    private int mFocusedSearchResultHighlightColor = 0xFFFF9800;
    private int mFocusedSearchResultIndex = FOCUSED_SEARCH_RESULT_INDEX_NONE;
    private int[] mSearchResultHighlights = new int[0];
    private int mAutoLinkMask;
    private boolean mLinksClickable = true;
    private int mHintTextColor = 0x80000000;
    private int mLinkTextColor = 0xFF3366CC;
    private ColorStateList mTextColors = ColorStateList.valueOf(0xFF000000);
    private ColorStateList mHintTextColors = ColorStateList.valueOf(0x80000000);
    private ColorStateList mLinkTextColors = ColorStateList.valueOf(0xFF3366CC);
    private boolean mShowSoftInputOnFocus = true;
    private boolean mHorizontallyScrolling;
    private int mMinWidth = -1;
    private int mMaxWidth = -1;
    private int mMinHeight = -1;
    private int mMaxHeight = -1;
    private int mMinEms = -1;
    private int mMaxEms = -1;
    private int mMarqueeRepeatLimit = 3;
    private int mExplicitLineHeight = -1;
    private boolean mSelectAllOnFocus;
    private boolean mCursorVisible = true;
    private boolean mFreezesText;
    private boolean mTextSelectable;
    private int mFirstBaselineToTopHeight = -1;
    private int mLastBaselineToBottomHeight = -1;
    private int mImeOptions;
    private int mImeActionId;
    private CharSequence mImeActionLabel;
    private LocaleList mImeHintLocales;
    private String mPrivateImeOptions;
    private TextView$OnEditorActionListener mOnEditorActionListener;
    private CharSequence mError;
    private Drawable mErrorDrawable;
    private TransformationMethod mTransformationMethod;
    private ActionMode.Callback mCustomSelectionActionModeCallback;
    private ActionMode.Callback mCustomInsertionActionModeCallback;
    private Drawable mTextSelectHandle;
    private Drawable mTextSelectHandleLeft;
    private Drawable mTextSelectHandleRight;
    private Drawable mTextCursorDrawable;
    private LocaleList mTextLocales = LocaleList.getDefault();
    private ColorStateList mCompoundDrawableTintList;
    private PorterDuff.Mode mCompoundDrawableTintMode;
    private BlendMode mCompoundDrawableTintBlendMode;
    private Layout mLayout;
    private Scroller mScroller;
    private String mFontFeatureSettings;
    private String mFontVariationSettings;
    private KeyListener mKeyListener;
    private MovementMethod mMovementMethod;
    private Highlights mHighlights;
    private TextClassifier mTextClassifier = TextClassifier.NO_OP;
    private PrecomputedText$Params mTextMetricsParams;
    private Editable.Factory mEditableFactory;
    private Spannable.Factory mSpannableFactory;
    private int mBatchEditNesting;

    private final ArrayList<TextWatcher> mTextWatchers = new ArrayList<>();
    private InputFilter[] mFilters = new InputFilter[0];
    private int mSelectionStart;
    private int mSelectionEnd;
    private CharSequence mHint;
    private Drawable mDrawableLeft;
    private Drawable mDrawableTop;
    private Drawable mDrawableRight;
    private Drawable mDrawableBottom;
    private Drawable mDrawableStart;
    private Drawable mDrawableEnd;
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
        int availableHeight = heightMode == MeasureSpec.UNSPECIFIED
                ? 0 : Math.max(0, heightSize - verticalPadding);
        resolveUniformAutoSize(availableWidth, availableHeight);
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
        if (mMinWidth >= 0) desiredWidth = Math.max(desiredWidth, mMinWidth);
        if (mMaxWidth >= 0) desiredWidth = Math.min(desiredWidth, mMaxWidth);
        if (mMinHeight >= 0) desiredHeight = Math.max(desiredHeight, mMinHeight);
        if (mMaxHeight >= 0) desiredHeight = Math.min(desiredHeight, mMaxHeight);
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
        boolean showingHint = (mText == null || mText.length() == 0) && mHint != null;
        int previousColor = mTextPaint.getColor();
        if (showingHint) mTextPaint.setColor(mHintTextColor);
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
        if (showingHint) mTextPaint.setColor(previousColor);
    }

    private void drawCompoundDrawables(Canvas canvas) {
        int left = getPaddingLeft();
        int top = getPaddingTop();
        int right = getWidth() - getPaddingRight();
        int bottom = getHeight() - getPaddingBottom();
        Drawable leftDrawable = getLeftCompoundDrawable();
        Drawable rightDrawable = getRightCompoundDrawable();
        if (leftDrawable != null) {
            Drawable drawable = leftDrawable;
            int width = drawable.getIntrinsicWidth();
            int height = drawable.getIntrinsicHeight();
            int drawTop = top + Math.max(0, (bottom - top - height) / 2);
            drawable.setBounds(left, drawTop, left + width, drawTop + height);
            drawable.draw(canvas);
        }
        if (rightDrawable != null) {
            Drawable drawable = rightDrawable;
            int width = drawable.getIntrinsicWidth();
            int height = drawable.getIntrinsicHeight();
            int drawTop = top + Math.max(0, (bottom - top - height) / 2);
            drawable.setBounds(right - width, drawTop, right, drawTop + height);
            drawable.draw(canvas);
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
        if (mTransformationMethod != null) {
            CharSequence transformed = mTransformationMethod.getTransformation(source, this);
            if (transformed != null) source = transformed;
        }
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
                int count = findBreak(paragraph, start, maxWidth);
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

    private int findBreak(String text, int start, float maxWidth) {
        int remaining = text.length() - start;
        if (remaining <= 0 || maxWidth <= 0) return remaining;
        if (mTextPaint.measureText(text, start, text.length()) <= maxWidth) {
            return remaining;
        }
        int low = 1;
        int high = remaining;
        int fit = 1;
        while (low <= high) {
            int middle = (low + high) >>> 1;
            if (mTextPaint.measureText(text, start, start + middle) <= maxWidth) {
                fit = middle;
                low = middle + 1;
            } else {
                high = middle - 1;
            }
        }
        if (start + fit < text.length()
                && !Character.isWhitespace(text.charAt(start + fit))) {
            for (int i = start + fit - 1; i > start; i--) {
                if (Character.isWhitespace(text.charAt(i))) {
                    return i - start + 1;
                }
            }
        }
        return fit;
    }

    public int getLineCount() {
        return mLines.size();
    }

    public int getLineHeight() {
        if (mExplicitLineHeight >= 0) return mExplicitLineHeight;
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
        onTextChanged(text, 0, oldLength, text.length());

        for (TextWatcher watcher : new ArrayList<>(mTextWatchers)) {
            watcher.onTextChanged(text, 0, oldLength, text.length());
            watcher.afterTextChanged(getEditableText());
        }
        mSelectionStart = 0;
        mSelectionEnd = text.length();
        mLayout = null;
        requestLayout();
        invalidate();
    }

    public void setText(int resid) {
        setText(getContext().getResources().getText(resid));
    }

    public void setText(int resid, TextView$BufferType type) {
        setText(getContext().getResources().getText(resid), type);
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
        mLayout = null;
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
        mTextSizeUnit = unit;
        mTextSize = TypedValue.applyDimension(
                unit, size, getResources().getDisplayMetrics());
        mBaseTextSize = mTextSize;
        mTextPaint.setTextSize(mTextSize);
        mLayout = null;
        requestLayout();
        invalidate();
    }

    public float getTextSize() {
        return mTextSize;
    }

    public void setTextColor(int color) {
        mTextColor = color;
        mTextColors = ColorStateList.valueOf(color);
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
        mLayout = null;
        requestLayout();
        invalidate();
    }

    public Typeface getTypeface() {
        return mTextPaint.getTypeface();
    }

    public void setTextScaleX(float size) {
        mTextScaleX = size;
        mTextPaint.setTextScaleX(size);
        mLayout = null;
        requestLayout();
        invalidate();
    }

    public float getTextScaleX() {
        return mTextScaleX;
    }

    public void setLineSpacing(float add, float mult) {
        mLineSpacingExtra = add;
        mLineSpacingMultiplier = mult;
        mLayout = null;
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
        mLayout = null;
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
        int length = length();
        start = Math.max(0, Math.min(start, length));
        stop = Math.max(0, Math.min(stop, length));
        if (mSelectionStart == start && mSelectionEnd == stop) return;
        mSelectionStart = start;
        mSelectionEnd = stop;
        onSelectionChanged(start, stop);
        invalidate();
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

    public void append(CharSequence text, int start, int end) {
        if (text == null) return;
        if (start < 0 || end < start || end > text.length()) {
            throw new IndexOutOfBoundsException();
        }
        append(text.subSequence(start, end));
    }

    public void setCompoundDrawables(Drawable left, Drawable top, Drawable right,
                                     Drawable bottom) {
        mDrawableLeft = left;
        mDrawableTop = top;
        mDrawableRight = right;
        mDrawableBottom = bottom;
        applyCompoundDrawableTint();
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
        Drawable drawable = getLeftCompoundDrawable();
        if (drawable != null) {
            result += drawable.getIntrinsicWidth() + mCompoundDrawablePadding;
        }
        return result;
    }

    public int getCompoundPaddingRight() {
        int result = getPaddingRight();
        Drawable drawable = getRightCompoundDrawable();
        if (drawable != null) {
            result += drawable.getIntrinsicWidth() + mCompoundDrawablePadding;
        }
        return result;
    }

    private Drawable getLeftCompoundDrawable() {
        if (mDrawableLeft != null) return mDrawableLeft;
        return getLayoutDirection() == LAYOUT_DIRECTION_RTL ? mDrawableEnd : mDrawableStart;
    }

    private Drawable getRightCompoundDrawable() {
        if (mDrawableRight != null) return mDrawableRight;
        return getLayoutDirection() == LAYOUT_DIRECTION_RTL ? mDrawableStart : mDrawableEnd;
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
        setTextKeepState(text, TextView$BufferType.NORMAL);
    }

    public void setTextKeepState(CharSequence text, TextView$BufferType type) {
        int start = getSelectionStart();
        int end = getSelectionEnd();
        setText(text, type);
        setSelection(start, end);
    }

    // ---- Auto-size ----

    public void setAutoSizeTextTypeWithDefaults(int autoSizeTextType) {
        if (autoSizeTextType != AUTO_SIZE_TEXT_TYPE_NONE
                && autoSizeTextType != AUTO_SIZE_TEXT_TYPE_UNIFORM) {
            throw new IllegalArgumentException("Unknown auto-size text type: "
                    + autoSizeTextType);
        }
        mAutoSizeTextType = autoSizeTextType;
        if (autoSizeTextType == AUTO_SIZE_TEXT_TYPE_UNIFORM) {
            float density = getResources().getDisplayMetrics().scaledDensity;
            mAutoSizeMinTextSize = Math.round(12.0f * density);
            mAutoSizeMaxTextSize = Math.round(112.0f * density);
            mAutoSizeStepGranularity = Math.max(1, Math.round(density));
            mAutoSizeTextAvailableSizes = new int[0];
        }
        requestLayout();
    }

    public void setAutoSizeTextTypeUniformWithConfiguration(
            int autoSizeMinTextSize, int autoSizeMaxTextSize,
            int autoSizeStepGranularity, int unit) {
        if (autoSizeMaxTextSize < autoSizeMinTextSize
                || autoSizeStepGranularity <= 0) {
            throw new IllegalArgumentException("Invalid auto-size configuration");
        }
        mAutoSizeTextType = AUTO_SIZE_TEXT_TYPE_UNIFORM;
        mAutoSizeMinTextSize = (int) sizeToPixels(unit, autoSizeMinTextSize);
        mAutoSizeMaxTextSize = (int) sizeToPixels(unit, autoSizeMaxTextSize);
        mAutoSizeStepGranularity = Math.max(1,
                (int) sizeToPixels(unit, autoSizeStepGranularity));
        mAutoSizeTextAvailableSizes = new int[0];
        requestLayout();
    }

    public void setAutoSizeTextTypeUniformWithPresetSizes(int[] presetSizes, int unit) {
        if (presetSizes == null) presetSizes = new int[0];
        int[] sizes = presetSizes.clone();
        java.util.Arrays.sort(sizes);
        mAutoSizeTextType = sizes.length == 0
                ? AUTO_SIZE_TEXT_TYPE_NONE : AUTO_SIZE_TEXT_TYPE_UNIFORM;
        mAutoSizeTextAvailableSizes = new int[sizes.length];
        for (int i = 0; i < sizes.length; i++) {
            mAutoSizeTextAvailableSizes[i] = (int) sizeToPixels(unit, sizes[i]);
        }
        if (mAutoSizeTextAvailableSizes.length > 0) {
            mAutoSizeMinTextSize = mAutoSizeTextAvailableSizes[0];
            mAutoSizeMaxTextSize = mAutoSizeTextAvailableSizes[
                    mAutoSizeTextAvailableSizes.length - 1];
        }
        requestLayout();
    }

    public int getAutoSizeTextType() { return mAutoSizeTextType; }
    public int getAutoSizeStepGranularity() { return mAutoSizeStepGranularity; }
    public int getAutoSizeMinTextSize() { return mAutoSizeMinTextSize; }
    public int getAutoSizeMaxTextSize() { return mAutoSizeMaxTextSize; }

    public int[] getAutoSizeTextAvailableSizes() {
        return mAutoSizeTextAvailableSizes.clone();
    }

    private float sizeToPixels(int unit, float size) {
        return TypedValue.applyDimension(unit, size,
                getResources().getDisplayMetrics());
    }

    private void resolveUniformAutoSize(int availableWidth, int availableHeight) {
        if (mAutoSizeTextType != AUTO_SIZE_TEXT_TYPE_UNIFORM) return;
        int[] candidates = mAutoSizeTextAvailableSizes;
        if (candidates.length == 0) {
            int min = Math.max(1, mAutoSizeMinTextSize);
            int max = Math.max(min, mAutoSizeMaxTextSize);
            int step = Math.max(1, mAutoSizeStepGranularity);
            int count = ((max - min) / step) + 1;
            candidates = new int[count];
            for (int i = 0; i < count; i++) candidates[i] = min + i * step;
        }
        int chosen = candidates[0];
        for (int i = candidates.length - 1; i >= 0; i--) {
            mTextPaint.setTextSize(candidates[i]);
            buildLines(availableWidth);
            int measuredHeight = Math.max(1, mLines.size()) * getLineHeight();
            if ((availableWidth <= 0 || maxLineWidth() <= availableWidth)
                    && (availableHeight <= 0 || measuredHeight <= availableHeight)) {
                chosen = candidates[i];
                break;
            }
        }
        mTextSize = chosen;
        mTextPaint.setTextSize(chosen);
    }

    private float maxLineWidth() {
        float width = 0.0f;
        for (String line : mLines) width = Math.max(width, mTextPaint.measureText(line));
        return width;
    }

    // ---- Text style and locale ----

    public void setTypeface(Typeface tf, int style) {
        setTypeface(Typeface.create(tf, style));
    }

    public void setElegantTextHeight(boolean elegant) {
        mElegantTextHeight = elegant;
        requestLayout();
        invalidate();
    }

    public boolean isElegantTextHeight() { return mElegantTextHeight; }

    public void setFallbackLineSpacing(boolean enabled) {
        mFallbackLineSpacing = enabled;
        requestLayout();
        invalidate();
    }

    public boolean isFallbackLineSpacing() { return mFallbackLineSpacing; }

    public void setUseBoundsForWidth(boolean useBoundsForWidth) {
        mUseBoundsForWidth = useBoundsForWidth;
        requestLayout();
    }

    public boolean getUseBoundsForWidth() { return mUseBoundsForWidth; }

    public void setShiftDrawingOffsetForStartOverhang(boolean shift) {
        mShiftDrawingOffsetForStartOverhang = shift;
        invalidate();
    }

    public boolean getShiftDrawingOffsetForStartOverhang() {
        return mShiftDrawingOffsetForStartOverhang;
    }

    public void setMinimumFontMetrics(Paint.FontMetrics metrics) {
        mMinimumFontMetrics = metrics;
        requestLayout();
        invalidate();
    }

    public Paint.FontMetrics getMinimumFontMetrics() { return mMinimumFontMetrics; }

    public void setLocalePreferredLineHeightForMinimumUsed(boolean used) {
        mLocalePreferredLineHeightForMinimumUsed = used;
        requestLayout();
    }

    public boolean isLocalePreferredLineHeightForMinimumUsed() {
        return mLocalePreferredLineHeightForMinimumUsed;
    }

    public int getTextSizeUnit() { return mTextSizeUnit; }

    public float getScaledTextSize() {
        float scaledDensity = getResources().getDisplayMetrics().scaledDensity;
        return scaledDensity > 0 ? mTextSize / scaledDensity : mTextSize;
    }

    public java.util.Locale getTextLocale() { return mTextLocales.get(0); }
    public LocaleList getTextLocales() { return mTextLocales; }

    public void setTextLocale(java.util.Locale locale) {
        setTextLocales(new LocaleList(locale));
    }

    public void setTextLocales(LocaleList locales) {
        if (locales == null || locales.isEmpty()) {
            throw new IllegalArgumentException("Locales cannot be empty");
        }
        mTextLocales = locales;
        mTextPaint.setTextLocales(locales);
        mLayout = null;
        requestLayout();
        invalidate();
    }

    // ---- Advanced drawable and text colors ----

    public void setTextColor(ColorStateList colors) {
        if (colors == null) throw new NullPointerException("Text color cannot be null");
        mTextColors = colors;
        mTextColor = colors.getDefaultColor();
        mTextPaint.setColor(mTextColor);
        invalidate();
    }

    public final ColorStateList getTextColors() { return mTextColors; }

    public void setHintTextColor(int color) {
        mHintTextColor = color;
        mHintTextColors = ColorStateList.valueOf(color);
        invalidate();
    }

    public final void setHintTextColor(ColorStateList colors) {
        mHintTextColors = colors != null ? colors : ColorStateList.valueOf(0);
        mHintTextColor = mHintTextColors.getDefaultColor();
        invalidate();
    }

    public final ColorStateList getHintTextColors() { return mHintTextColors; }
    public final int getCurrentHintTextColor() { return mHintTextColor; }

    public final void setLinkTextColor(int color) {
        mLinkTextColor = color;
        mLinkTextColors = ColorStateList.valueOf(color);
        invalidate();
    }

    public final void setLinkTextColor(ColorStateList colors) {
        mLinkTextColors = colors != null ? colors : ColorStateList.valueOf(0);
        mLinkTextColor = mLinkTextColors.getDefaultColor();
        invalidate();
    }

    public final ColorStateList getLinkTextColors() { return mLinkTextColors; }

    public void setCompoundDrawablesWithIntrinsicBounds(
            Drawable left, Drawable top, Drawable right, Drawable bottom) {
        setCompoundDrawables(left, top, right, bottom);
    }

    public void setCompoundDrawablesRelative(
            Drawable start, Drawable top, Drawable end, Drawable bottom) {
        mDrawableStart = start;
        mDrawableEnd = end;
        mDrawableTop = top;
        mDrawableBottom = bottom;
        applyCompoundDrawableTint();
        requestLayout();
        invalidate();
    }

    public void setCompoundDrawablesRelativeWithIntrinsicBounds(
            int start, int top, int end, int bottom) {
        setCompoundDrawablesRelative(
                start == 0 ? null : getContext().getDrawable(start),
                top == 0 ? null : getContext().getDrawable(top),
                end == 0 ? null : getContext().getDrawable(end),
                bottom == 0 ? null : getContext().getDrawable(bottom));
    }

    public void setCompoundDrawablesRelativeWithIntrinsicBounds(
            Drawable start, Drawable top, Drawable end, Drawable bottom) {
        setCompoundDrawablesRelative(start, top, end, bottom);
    }

    public Drawable[] getCompoundDrawablesRelative() {
        return new Drawable[]{mDrawableStart, mDrawableTop, mDrawableEnd, mDrawableBottom};
    }

    public void setCompoundDrawableTintList(ColorStateList tint) {
        mCompoundDrawableTintList = tint;
        applyCompoundDrawableTint();
        invalidate();
    }

    public ColorStateList getCompoundDrawableTintList() {
        return mCompoundDrawableTintList;
    }

    public void setCompoundDrawableTintMode(PorterDuff.Mode tintMode) {
        mCompoundDrawableTintMode = tintMode;
        applyCompoundDrawableTint();
        invalidate();
    }

    public void setCompoundDrawableTintBlendMode(BlendMode blendMode) {
        mCompoundDrawableTintBlendMode = blendMode;
        applyCompoundDrawableTint();
        invalidate();
    }

    public PorterDuff.Mode getCompoundDrawableTintMode() {
        return mCompoundDrawableTintMode;
    }

    public BlendMode getCompoundDrawableTintBlendMode() {
        return mCompoundDrawableTintBlendMode;
    }

    private void applyCompoundDrawableTint() {
        Drawable[] drawables = {
                mDrawableLeft, mDrawableTop, mDrawableRight, mDrawableBottom,
                mDrawableStart, mDrawableEnd
        };
        for (Drawable drawable : drawables) {
            if (drawable == null) continue;
            drawable.setTintList(mCompoundDrawableTintList);
            drawable.setTintMode(mCompoundDrawableTintMode);
            drawable.setTintBlendMode(mCompoundDrawableTintBlendMode);
        }
    }

    public int getCompoundPaddingStart() {
        return getLayoutDirection() == LAYOUT_DIRECTION_RTL
                ? getCompoundPaddingRight() : getCompoundPaddingLeft();
    }

    public int getCompoundPaddingEnd() {
        return getLayoutDirection() == LAYOUT_DIRECTION_RTL
                ? getCompoundPaddingLeft() : getCompoundPaddingRight();
    }

    public int getTotalPaddingStart() {
        return getLayoutDirection() == LAYOUT_DIRECTION_RTL
                ? getTotalPaddingRight() : getTotalPaddingLeft();
    }

    public int getTotalPaddingEnd() {
        return getLayoutDirection() == LAYOUT_DIRECTION_RTL
                ? getTotalPaddingLeft() : getTotalPaddingRight();
    }

    public void setFirstBaselineToTopHeight(int firstBaselineToTopHeight) {
        if (firstBaselineToTopHeight < 0) {
            throw new IllegalArgumentException("Baseline cannot be negative");
        }
        mFirstBaselineToTopHeight = firstBaselineToTopHeight;
        int ascent = mTextPaint.getFontMetricsInt().ascent;
        setPadding(getPaddingLeft(),
                Math.max(0, firstBaselineToTopHeight + ascent),
                getPaddingRight(), getPaddingBottom());
        requestLayout();
        invalidate();
    }

    public void setLastBaselineToBottomHeight(int lastBaselineToBottomHeight) {
        if (lastBaselineToBottomHeight < 0) {
            throw new IllegalArgumentException("Baseline cannot be negative");
        }
        mLastBaselineToBottomHeight = lastBaselineToBottomHeight;
        int descent = mTextPaint.getFontMetricsInt().descent;
        setPadding(getPaddingLeft(), getPaddingTop(), getPaddingRight(),
                Math.max(0, lastBaselineToBottomHeight + descent));
        requestLayout();
        invalidate();
    }

    public int getFirstBaselineToTopHeight() { return mFirstBaselineToTopHeight; }
    public int getLastBaselineToBottomHeight() { return mLastBaselineToBottomHeight; }

    public int getHighlightColor() { return mHighlightColor; }

    public void setHighlightColor(int color) {
        mHighlightColor = color;
        invalidate();
    }

    public void setShadowLayer(float radius, float dx, float dy, int color) {
        mShadowRadius = radius;
        mShadowDx = dx;
        mShadowDy = dy;
        mShadowColor = color;
        mTextPaint.setShadowLayer(radius, dx, dy, color);
        invalidate();
    }

    public float getShadowRadius() { return mShadowRadius; }
    public float getShadowDx() { return mShadowDx; }
    public float getShadowDy() { return mShadowDy; }
    public int getShadowColor() { return mShadowColor; }

    public int getPaintFlags() { return mTextPaint.getFlags(); }

    public void setPaintFlags(int flags) {
        mTextPaint.setFlags(flags);
        requestLayout();
        invalidate();
    }

    public void setHorizontallyScrolling(boolean whether) {
        mHorizontallyScrolling = whether;
        requestLayout();
    }

    public final boolean isHorizontallyScrollable() { return mHorizontallyScrolling; }

    public int getMinLines() { return mMinLines; }
    public int getMinHeight() { return mMinHeight; }
    public int getMaxHeight() { return mMaxHeight; }
    public int getMinWidth() { return mMinWidth; }
    public int getMaxWidth() { return mMaxWidth; }
    public int getMinEms() { return mMinEms; }
    public int getMaxEms() { return mMaxEms; }

    private int emToPixels(int ems) {
        return Math.max(0, Math.round(ems * mTextPaint.getFontSpacing()));
    }

    public void setMinHeight(int minPixels) {
        mMinHeight = Math.max(0, minPixels);
        requestLayout();
    }

    public void setMaxHeight(int maxPixels) {
        mMaxHeight = Math.max(0, maxPixels);
        requestLayout();
    }

    public void setMinWidth(int minPixels) {
        mMinWidth = Math.max(0, minPixels);
        requestLayout();
    }

    public void setMaxWidth(int maxPixels) {
        mMaxWidth = Math.max(0, maxPixels);
        requestLayout();
    }

    public void setMinEms(int minEms) {
        mMinEms = Math.max(0, minEms);
        setMinWidth(emToPixels(mMinEms));
    }

    public void setMaxEms(int maxEms) {
        mMaxEms = Math.max(0, maxEms);
        setMaxWidth(emToPixels(mMaxEms));
    }

    public void setEms(int ems) {
        setMinEms(ems);
        setMaxEms(ems);
    }

    public void setHeight(int pixels) {
        mMinHeight = Math.max(0, pixels);
        mMaxHeight = Math.max(0, pixels);
        requestLayout();
    }

    public void setWidth(int pixels) {
        setMinWidth(pixels);
        setMaxWidth(pixels);
    }

    public void setAutoLinkMask(int mask) { mAutoLinkMask = mask & 0x0F; }
    public final int getAutoLinkMask() { return mAutoLinkMask; }
    public final void setLinksClickable(boolean whether) { mLinksClickable = whether; }
    public final boolean getLinksClickable() { return mLinksClickable; }

    public final void setShowSoftInputOnFocus(boolean show) {
        mShowSoftInputOnFocus = show;
    }

    public final boolean getShowSoftInputOnFocus() {
        return mShowSoftInputOnFocus;
    }

    // ---- Selection, transformation and layout ----

    public boolean hasSelection() {
        return mSelectionEnd > mSelectionStart;
    }

    public String getSelectedText() {
        if (!hasSelection()) return null;
        CharSequence text = mText != null ? mText : "";
        return text.subSequence(mSelectionStart, mSelectionEnd).toString();
    }

    protected void onTextChanged(CharSequence text, int start,
                                 int lengthBefore, int lengthAfter) {
    }

    protected void onSelectionChanged(int selStart, int selEnd) {
    }

    public final TransformationMethod getTransformationMethod() {
        return mTransformationMethod;
    }

    public final void setTransformationMethod(TransformationMethod method) {
        mTransformationMethod = method;
        mLayout = null;
        requestLayout();
        invalidate();
    }

    public CharSequence getTransformed() {
        CharSequence text = mText != null ? mText : "";
        return mTransformationMethod != null
                ? mTransformationMethod.getTransformation(text, this) : text;
    }

    protected boolean getDefaultEditable() { return false; }

    public final Layout getLayout() {
        if (mLayout == null) {
            int width = Math.max(1, getWidth() - getCompoundPaddingLeft()
                    - getCompoundPaddingRight());
            Layout.Alignment alignment = Layout.Alignment.ALIGN_NORMAL;
            int horizontal = mGravity & Gravity.HORIZONTAL_GRAVITY_MASK;
            if (horizontal == Gravity.CENTER_HORIZONTAL) {
                alignment = Layout.Alignment.ALIGN_CENTER;
            } else if (horizontal == Gravity.RIGHT) {
                alignment = Layout.Alignment.ALIGN_RIGHT;
            }
            CharSequence text = mText != null ? mText : "";
            mLayout = new StaticLayout(text, 0, text.length(), mTextPaint,
                    width, alignment, mLineSpacingMultiplier, mLineSpacingExtra,
                    mIncludeFontPadding, mEllipsize, width);
        }
        return mLayout;
    }

    public int getLineBounds(int line, Rect bounds) {
        return getLayout().getLineBounds(line, bounds);
    }

    public void getFocusedRect(Rect rect) {
        if (rect == null) return;
        super.getFocusedRect(rect);
        if (mLayout == null) return;
        int line = mLayout.getLineForOffset(mSelectionEnd);
        Rect lineBounds = new Rect();
        mLayout.getLineBounds(line, lineBounds);
        rect.set(lineBounds.left + getCompoundPaddingLeft(),
                lineBounds.top + getExtendedPaddingTop(),
                lineBounds.right + getCompoundPaddingLeft(),
                lineBounds.bottom + getExtendedPaddingTop());
    }

    public int getOffsetForPosition(float x, float y) {
        Layout layout = getLayout();
        int line = layout.getLineForVertical((int) y - getExtendedPaddingTop());
        return layout.getOffsetForHorizontal(line,
                x - getCompoundPaddingLeft());
    }

    public TextDirectionHeuristic getTextDirectionHeuristic() {
        return TextDirectionHeuristics.FIRSTSTRONG_LTR;
    }

    // ---- Text metrics and scroll state ----

    public int getMarqueeRepeatLimit() { return mMarqueeRepeatLimit; }

    public void setMarqueeRepeatLimit(int marqueeLimit) {
        mMarqueeRepeatLimit = marqueeLimit;
    }

    public void setSelectAllOnFocus(boolean selectAllOnFocus) {
        mSelectAllOnFocus = selectAllOnFocus;
    }

    public void setCursorVisible(boolean visible) {
        mCursorVisible = visible;
        invalidate();
    }

    public boolean isCursorVisible() { return mCursorVisible; }
    public boolean isSingleLine() { return mMaxLines == 1 && mMinLines != 1; }
    public boolean isTextSelectable() { return mTextSelectable; }

    public void setTextIsSelectable(boolean selectable) {
        mTextSelectable = selectable;
        setFocusable(selectable || isFocusable());
        setFocusableInTouchMode(selectable);
        invalidate();
    }

    public boolean getFreezesText() { return mFreezesText; }
    public void setFreezesText(boolean freezesText) { mFreezesText = freezesText; }

    public boolean hasOverlappingRendering() { return false; }
    public boolean isSuggestionsEnabled() { return (mInputType & 0xF) == 1; }

    protected float getLeftFadingEdgeStrength() { return 0.0f; }
    protected float getRightFadingEdgeStrength() { return 0.0f; }

    protected int computeHorizontalScrollRange() {
        return (int) Math.ceil(maxLineWidth());
    }

    protected int computeVerticalScrollRange() {
        return getLayout().getHeight();
    }

    protected int computeVerticalScrollExtent() {
        return Math.max(0, getHeight() - getCompoundPaddingTop()
                - getCompoundPaddingBottom());
    }

    public void computeScroll() {
    }

    public boolean bringPointIntoView(int offset) {
        return bringPointIntoView(offset, false);
    }

    public boolean bringPointIntoView(int offset, boolean next) {
        if (offset < 0) offset = 0;
        if (offset > length()) offset = length();
        setSelection(offset);
        return true;
    }

    public boolean moveCursorToVisibleOffset() {
        return hasSelection();
    }

    public void clearComposingText() {
    }

    public void debug(int depth) {
    }

    // ---- Save state and drawable integration ----

    public Parcelable onSaveInstanceState() {
        TextView$SavedState state = new TextView$SavedState(super.onSaveInstanceState());
        state.text = mFreezesText || isTextSelectable() ? mText : null;
        state.selectionStart = mSelectionStart;
        state.selectionEnd = mSelectionEnd;
        return state;
    }

    public void onRestoreInstanceState(Parcelable state) {
        if (!(state instanceof TextView$SavedState)) {
            super.onRestoreInstanceState(state);
            return;
        }
        TextView$SavedState ss = (TextView$SavedState) state;
        super.onRestoreInstanceState(ss.getSuperState());
        if (ss.text != null) setText(ss.text);
        setSelection(ss.selectionStart, ss.selectionEnd);
        requestLayout();
    }

    protected boolean setFrame(int left, int top, int right, int bottom) {
        boolean changed = getLeft() != left || getTop() != top
                || getRight() != right || getBottom() != bottom;
        if (changed) {
            setLeftTopRightBottom(left, top, right, bottom);
            mLayout = null;
        }
        return changed;
    }

    protected int[] onCreateDrawableState(int extraSpace) {
        return super.onCreateDrawableState(extraSpace);
    }

    protected boolean verifyDrawable(Drawable who) {
        return super.verifyDrawable(who) || who == mDrawableLeft
                || who == mDrawableTop || who == mDrawableRight
                || who == mDrawableBottom || who == mDrawableStart
                || who == mDrawableEnd || who == mErrorDrawable
                || who == mTextSelectHandle || who == mTextSelectHandleLeft
                || who == mTextSelectHandleRight || who == mTextCursorDrawable;
    }

    public void drawableStateChanged() {
        super.drawableStateChanged();
        invalidate();
    }

    public void drawableHotspotChanged(float x, float y) {
        super.drawableHotspotChanged(x, y);
        Drawable[] drawables = {
                mDrawableLeft, mDrawableTop, mDrawableRight, mDrawableBottom,
                mDrawableStart, mDrawableEnd
        };
        for (Drawable drawable : drawables) {
            if (drawable != null) drawable.setHotspot(x, y);
        }
    }

    public void jumpDrawablesToCurrentState() {
        super.jumpDrawablesToCurrentState();
        Drawable[] drawables = {
                mDrawableLeft, mDrawableTop, mDrawableRight, mDrawableBottom,
                mDrawableStart, mDrawableEnd
        };
        for (Drawable drawable : drawables) {
            if (drawable != null) drawable.jumpToCurrentState();
        }
    }

    public void invalidateDrawable(Drawable drawable) {
        if (drawable == null) return;
        invalidate();
    }

    // ---- Selection handles and IME state ----

    public Drawable getTextSelectHandle() { return mTextSelectHandle; }
    public Drawable getTextSelectHandleLeft() { return mTextSelectHandleLeft; }
    public Drawable getTextSelectHandleRight() { return mTextSelectHandleRight; }
    public Drawable getTextCursorDrawable() { return mTextCursorDrawable; }

    public void setTextSelectHandle(Drawable drawable) {
        mTextSelectHandle = drawable;
    }

    public void setTextSelectHandle(int resId) {
        setTextSelectHandle(resId == 0 ? null : getContext().getDrawable(resId));
    }

    public void setTextSelectHandleLeft(Drawable drawable) {
        mTextSelectHandleLeft = drawable;
    }

    public void setTextSelectHandleLeft(int resId) {
        setTextSelectHandleLeft(resId == 0 ? null : getContext().getDrawable(resId));
    }

    public void setTextSelectHandleRight(Drawable drawable) {
        mTextSelectHandleRight = drawable;
    }

    public void setTextSelectHandleRight(int resId) {
        setTextSelectHandleRight(resId == 0 ? null : getContext().getDrawable(resId));
    }

    public void setTextCursorDrawable(Drawable drawable) {
        mTextCursorDrawable = drawable;
        invalidate();
    }

    public void setTextCursorDrawable(int resId) {
        setTextCursorDrawable(resId == 0 ? null : getContext().getDrawable(resId));
    }

    public int getImeOptions() { return mImeOptions; }

    public void setImeOptions(int imeOptions) {
        mImeOptions = imeOptions;
    }

    public void setImeActionLabel(CharSequence label, int actionId) {
        mImeActionLabel = label;
        mImeActionId = actionId;
    }

    public CharSequence getImeActionLabel() { return mImeActionLabel; }
    public int getImeActionId() { return mImeActionId; }

    public void setOnEditorActionListener(TextView$OnEditorActionListener listener) {
        mOnEditorActionListener = listener;
    }

    public void onEditorAction(int actionCode) {
        if (mOnEditorActionListener != null) {
            mOnEditorActionListener.onEditorAction(this, actionCode, null);
        }
    }

    public void setPrivateImeOptions(String type) {
        mPrivateImeOptions = type;
    }

    public String getPrivateImeOptions() { return mPrivateImeOptions; }

    public void setImeHintLocales(LocaleList hintLocales) {
        mImeHintLocales = hintLocales;
    }

    public LocaleList getImeHintLocales() { return mImeHintLocales; }

    public void setInputExtras(int xmlResId)
            throws java.io.IOException, org.xmlpull.v1.XmlPullParserException {
        if (xmlResId == 0) throw new IllegalArgumentException("xmlResId is 0");
    }

    public Bundle getInputExtras(boolean create) {
        return create ? new Bundle() : null;
    }

    public void setRawInputType(int type) {
        mInputType = type;
        requestLayout();
        invalidate();
    }

    public CharSequence getError() { return mError; }

    public void setError(CharSequence error) {
        setError(error, null);
    }

    public void setError(CharSequence error, Drawable icon) {
        mError = error;
        mErrorDrawable = icon;
        requestLayout();
        invalidate();
    }

    public String[] getAutofillHints() { return new String[0]; }

    public CharSequence getAccessibilityClassName() {
        return "android.widget.TextView";
    }

    public void findViewsWithText(ArrayList<View> outViews,
                                  CharSequence searched, int flags) {
        super.findViewsWithText(outViews, searched, flags);
    }

    public void onRtlPropertiesChanged(int layoutDirection) {
        super.onRtlPropertiesChanged(layoutDirection);
        mLayout = null;
        requestLayout();
        invalidate();
    }

    public void onConfigurationChanged(android.content.res.Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        mLayout = null;
        requestLayout();
    }

    public boolean onPreDraw() { return true; }

    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        mLayout = null;
    }

    public void onScreenStateChanged(int screenState) {
        super.onScreenStateChanged(screenState);
    }

    public void onVisibilityAggregated(boolean isVisible) {
        super.onVisibilityAggregated(isVisible);
    }

    protected void onVisibilityChanged(View changedView, int visibility) {
        super.onVisibilityChanged(changedView, visibility);
    }

    public void onWindowFocusChanged(boolean hasWindowFocus) {
        super.onWindowFocusChanged(hasWindowFocus);
    }

    // ---- View hooks used by text fields ----

    public void setEnabled(boolean enabled) {
        super.setEnabled(enabled);
        int[] state = getDrawableState();
        mTextColor = mTextColors.getColorForState(state, mTextColors.getDefaultColor());
        mTextPaint.setColor(mTextColor);
        invalidate();
    }

    public void setSelected(boolean selected) {
        super.setSelected(selected);
        mTextColor = mTextColors.getColorForState(getDrawableState(),
                mTextColors.getDefaultColor());
        mTextPaint.setColor(mTextColor);
        invalidate();
    }

    public void setPadding(int left, int top, int right, int bottom) {
        super.setPadding(left, top, right, bottom);
        mLayout = null;
        requestLayout();
        invalidate();
    }

    public void setPaddingRelative(int start, int top, int end, int bottom) {
        super.setPaddingRelative(start, top, end, bottom);
        mLayout = null;
        requestLayout();
        invalidate();
    }

    public void setLineHeight(int lineHeight) {
        if (lineHeight < 0) {
            throw new IllegalArgumentException("Line height cannot be negative");
        }
        mExplicitLineHeight = lineHeight;
        mLayout = null;
        requestLayout();
        invalidate();
    }

    public void setLineHeight(int unit, float lineHeight) {
        setLineHeight(Math.round(sizeToPixels(unit, lineHeight)));
    }

    public void setBreakStrategy(int breakStrategy) { mBreakStrategy = breakStrategy; }
    public int getBreakStrategy() { return mBreakStrategy; }

    public void setHyphenationFrequency(int frequency) {
        mHyphenationFrequency = frequency;
    }

    public int getHyphenationFrequency() { return mHyphenationFrequency; }

    public void setLineBreakStyle(int style) { mLineBreakStyle = style; }
    public void setLineBreakWordStyle(int style) { mLineBreakWordStyle = style; }
    public int getLineBreakStyle() { return mLineBreakStyle; }
    public int getLineBreakWordStyle() { return mLineBreakWordStyle; }
    public void setJustificationMode(int mode) { mJustificationMode = mode; }
    public int getJustificationMode() { return mJustificationMode; }

    public String getFontFeatureSettings() { return mFontFeatureSettings; }
    public String getFontVariationSettings() { return mFontVariationSettings; }

    public void setFontFeatureSettings(String settings) {
        mFontFeatureSettings = settings;
        requestLayout();
        invalidate();
    }

    public boolean setFontVariationSettings(String settings) {
        mFontVariationSettings = settings;
        requestLayout();
        invalidate();
        return true;
    }

    public void setSearchResultHighlights(int... ranges) {
        mSearchResultHighlights = ranges == null ? new int[0] : ranges.clone();
        invalidate();
    }

    public int[] getSearchResultHighlights() {
        return mSearchResultHighlights.clone();
    }

    public void setFocusedSearchResultIndex(int index) {
        mFocusedSearchResultIndex = index;
        invalidate();
    }

    public int getFocusedSearchResultIndex() { return mFocusedSearchResultIndex; }

    public void setSearchResultHighlightColor(int color) {
        mSearchResultHighlightColor = color;
        invalidate();
    }

    public int getSearchResultHighlightColor() { return mSearchResultHighlightColor; }

    public void setFocusedSearchResultHighlightColor(int color) {
        mFocusedSearchResultHighlightColor = color;
        invalidate();
    }

    public int getFocusedSearchResultHighlightColor() {
        return mFocusedSearchResultHighlightColor;
    }

    public void setCustomSelectionActionModeCallback(ActionMode.Callback callback) {
        mCustomSelectionActionModeCallback = callback;
    }

    public ActionMode.Callback getCustomSelectionActionModeCallback() {
        return mCustomSelectionActionModeCallback;
    }

    public void setCustomInsertionActionModeCallback(ActionMode.Callback callback) {
        mCustomInsertionActionModeCallback = callback;
    }

    public ActionMode.Callback getCustomInsertionActionModeCallback() {
        return mCustomInsertionActionModeCallback;
    }

    public void setScroller(Scroller scroller) { mScroller = scroller; }

    protected boolean isPaddingOffsetRequired() { return false; }
    protected int getLeftPaddingOffset() { return 0; }
    protected int getTopPaddingOffset() { return 0; }
    protected int getBottomPaddingOffset() { return 0; }
    protected int getRightPaddingOffset() { return 0; }

    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        super.onLayout(changed, left, top, right, bottom);
        mLayout = null;
    }

    protected void onFocusChanged(boolean focused, int direction, Rect previouslyFocusedRect) {
        super.onFocusChanged(focused, direction, previouslyFocusedRect);
        if (focused && mSelectAllOnFocus) setSelection(0, length());
    }

    protected void onScrollChanged(int horiz, int vert, int oldHoriz, int oldVert) {
        super.onScrollChanged(horiz, vert, oldHoriz, oldVert);
    }

    public boolean onTouchEvent(MotionEvent event) {
        return super.onTouchEvent(event);
    }

    public boolean onGenericMotionEvent(MotionEvent event) {
        return super.onGenericMotionEvent(event);
    }

    public boolean onTrackballEvent(MotionEvent event) {
        return super.onTrackballEvent(event);
    }

    public boolean onKeyDown(int keyCode, KeyEvent event) {
        return super.onKeyDown(keyCode, event);
    }

    public boolean onKeyMultiple(int keyCode, int repeatCount, KeyEvent event) {
        return super.onKeyMultiple(keyCode, repeatCount, event);
    }

    public boolean onKeyUp(int keyCode, KeyEvent event) {
        return super.onKeyUp(keyCode, event);
    }

    public boolean onKeyPreIme(int keyCode, KeyEvent event) {
        return super.onKeyPreIme(keyCode, event);
    }

    public boolean onKeyShortcut(int keyCode, KeyEvent event) {
        return super.onKeyShortcut(keyCode, event);
    }

    protected void onCreateContextMenu(ContextMenu menu) {
    }

    public boolean showContextMenu() { return super.showContextMenu(); }

    public boolean showContextMenu(float x, float y) {
        return super.showContextMenu(x, y);
    }

    public boolean performLongClick() { return super.performLongClick(); }
    public void cancelLongPress() { super.cancelLongPress(); }

    public boolean didTouchFocusSelect() { return false; }
    public boolean isInputMethodTarget() { return isFocused() && isShown(); }
    public boolean isAutoHandwritingEnabled() { return false; }
    public boolean onCheckIsTextEditor() { return true; }

    public boolean onDragEvent(DragEvent event) { return super.onDragEvent(event); }

    public PointerIcon onResolvePointerIcon(MotionEvent event, int pointerIndex) {
        return super.onResolvePointerIcon(event, pointerIndex);
    }

    public boolean onTextContextMenuItem(int id) { return false; }

    public void sendAccessibilityEventUnchecked(AccessibilityEvent event) {
        super.sendAccessibilityEventUnchecked(event);
    }

    public int getAutofillType() { return 1; }

    public AutofillValue getAutofillValue() {
        return AutofillValue.forText(mText != null ? mText : "");
    }

    public void autofill(AutofillValue value) {
        if (value == null || !value.isText()) return;
        setText(value.getTextValue());
    }

    public void addExtraDataToAccessibilityNodeInfo(
            android.view.accessibility.AccessibilityNodeInfo info,
            String extraDataKey, Bundle arguments) {
    }

    // ---- Editor, spans and platform text services ----

    public final KeyListener getKeyListener() { return mKeyListener; }

    public void setKeyListener(KeyListener input) {
        mKeyListener = input;
        if (input != null) mInputType = input.getInputType();
        requestLayout();
        invalidate();
    }

    protected MovementMethod getDefaultMovementMethod() { return null; }
    public final MovementMethod getMovementMethod() { return mMovementMethod; }

    public final void setMovementMethod(MovementMethod movement) {
        mMovementMethod = movement;
    }

    public final void setEditableFactory(Editable.Factory factory) {
        mEditableFactory = factory;
    }

    public final void setSpannableFactory(Spannable.Factory factory) {
        mSpannableFactory = factory;
    }

    public void beginBatchEdit() {
        mBatchEditNesting++;
        if (mBatchEditNesting == 1) onBeginBatchEdit();
    }

    public void endBatchEdit() {
        if (mBatchEditNesting <= 0) return;
        mBatchEditNesting--;
        if (mBatchEditNesting == 0) onEndBatchEdit();
    }

    public void onBeginBatchEdit() {
    }

    public void onEndBatchEdit() {
    }

    public boolean extractText(ExtractedTextRequest request, ExtractedText outText) {
        if (outText == null) throw new NullPointerException("outText");
        outText.flags = mMaxLines == 1 ? ExtractedText.FLAG_SINGLE_LINE : 0;
        outText.startOffset = 0;
        outText.partialStartOffset = -1;
        outText.partialEndOffset = -1;
        outText.selectionStart = mSelectionStart;
        outText.selectionEnd = mSelectionEnd;
        outText.text = mText != null ? mText : "";
        outText.hint = mHint;
        if (request != null && request.hintMaxChars > 0
                && outText.text.length() > request.hintMaxChars) {
            outText.text = outText.text.subSequence(0, request.hintMaxChars);
        }
        return true;
    }

    public void setExtractedText(ExtractedText text) {
        if (text == null) return;
        setText(text.text);
        setSelection(text.selectionStart, text.selectionEnd);
    }

    public InputConnection onCreateInputConnection(EditorInfo outAttrs) {
        return null;
    }

    public void onCommitCompletion(CompletionInfo text) {
    }

    public void onCommitCorrection(CorrectionInfo info) {
    }

    public boolean onPrivateIMECommand(String action, Bundle data) {
        return false;
    }

    public void setHighlights(Highlights highlights) {
        mHighlights = highlights;
        invalidate();
    }

    public Highlights getHighlights() { return mHighlights; }

    public void setTextClassifier(TextClassifier textClassifier) {
        mTextClassifier = textClassifier != null
                ? textClassifier : TextClassifier.NO_OP;
    }

    public TextClassifier getTextClassifier() { return mTextClassifier; }

    public PrecomputedText$Params getTextMetricsParams() {
        if (mTextMetricsParams == null) {
            mTextMetricsParams = new PrecomputedText$Params(mTextPaint,
                    getTextDirectionHeuristic(), mBreakStrategy,
                    mHyphenationFrequency, new android.graphics.text.LineBreakConfig(
                            mLineBreakStyle, mLineBreakWordStyle, mHyphenationFrequency));
        }
        return mTextMetricsParams;
    }

    public void setTextMetricsParams(PrecomputedText$Params params) {
        if (params == null) throw new NullPointerException("params");
        mTextMetricsParams = params;
        mTextPaint.set(params.getTextPaint());
        mTextSize = mTextPaint.getTextSize();
        mBreakStrategy = params.getBreakStrategy();
        mHyphenationFrequency = params.getHyphenationFrequency();
        requestLayout();
        invalidate();
    }

    public URLSpan[] getUrls() {
        if (!(mText instanceof android.text.Spanned)) return new URLSpan[0];
        return ((android.text.Spanned) mText).getSpans(0, mText.length(), URLSpan.class);
    }

    public ContentInfo onReceiveContent(ContentInfo payload) {
        return payload;
    }

    public void onCreateViewTranslationRequest(
            int[] supportedFormats, Consumer<ViewTranslationRequest> requestsCollector) {
        // Translation requests are emitted by the host bridge when translation
        // support is enabled for the Scene.
    }

    public void setTextAppearance(int resId) {
        setTextAppearance(getContext(), resId);
    }

    public void setTextAppearance(Context context, int resId) {
        if (resId == 0) return;
        // Theme/style parsing remains a resource seam. The text state is still
        // refreshed so callers observe a deterministic layout pass.
        mLayout = null;
        requestLayout();
        invalidate();
    }
}
