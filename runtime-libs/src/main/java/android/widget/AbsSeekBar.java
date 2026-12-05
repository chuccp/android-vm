package android.widget;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.MotionEvent;

/** Seek-bar base with keyboard progress, thumb and drag semantics. */
public abstract class AbsSeekBar extends ProgressBar {
    private int mKeyProgressIncrement = 1;
    private Drawable mThumb;
    private Drawable mTickMark;
    private int mThumbOffset;
    private boolean mSplitTrack;
    private android.content.res.ColorStateList mThumbTint;
    private android.content.res.ColorStateList mTickMarkTint;
    private android.graphics.PorterDuff.Mode mThumbTintMode;
    private android.graphics.PorterDuff.Mode mTickMarkTintMode;
    private android.graphics.BlendMode mThumbTintBlendMode;
    private android.graphics.BlendMode mTickMarkTintBlendMode;
    private java.util.List<android.graphics.Rect> mGestureExclusionRects =
            java.util.Collections.emptyList();
    private boolean mIsDragging;

    public AbsSeekBar(Context context) { this(context, null); }
    public AbsSeekBar(Context context, AttributeSet attrs) { this(context, attrs, 0); }
    public AbsSeekBar(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }
    public AbsSeekBar(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public int getKeyProgressIncrement() { return mKeyProgressIncrement; }
    public void setKeyProgressIncrement(int increment) {
        mKeyProgressIncrement = Math.max(1, increment);
    }
    public boolean getSplitTrack() { return mSplitTrack; }
    public void setSplitTrack(boolean splitTrack) { mSplitTrack = splitTrack; }
    public Drawable getThumb() { return mThumb; }
    public void setThumb(Drawable thumb) { mThumb = thumb; invalidate(); }
    public int getThumbOffset() { return mThumbOffset; }
    public void setThumbOffset(int offset) { mThumbOffset = offset; requestLayout(); }
    public Drawable getTickMark() { return mTickMark; }
    public void setTickMark(Drawable tickMark) { mTickMark = tickMark; invalidate(); }
    public void setThumbTintList(android.content.res.ColorStateList tint) { mThumbTint = tint; }
    public android.content.res.ColorStateList getThumbTintList() { return mThumbTint; }
    public void setThumbTintMode(android.graphics.PorterDuff.Mode mode) { mThumbTintMode = mode; }
    public android.graphics.PorterDuff.Mode getThumbTintMode() { return mThumbTintMode; }
    public void setThumbTintBlendMode(android.graphics.BlendMode mode) {
        mThumbTintBlendMode = mode;
    }
    public android.graphics.BlendMode getThumbTintBlendMode() {
        return mThumbTintBlendMode;
    }
    public void setTickMarkTintList(android.content.res.ColorStateList tint) { mTickMarkTint = tint; }
    public android.content.res.ColorStateList getTickMarkTintList() { return mTickMarkTint; }
    public void setTickMarkTintMode(android.graphics.PorterDuff.Mode mode) { mTickMarkTintMode = mode; }
    public android.graphics.PorterDuff.Mode getTickMarkTintMode() { return mTickMarkTintMode; }
    public void setTickMarkTintBlendMode(android.graphics.BlendMode mode) {
        mTickMarkTintBlendMode = mode;
    }
    public android.graphics.BlendMode getTickMarkTintBlendMode() {
        return mTickMarkTintBlendMode;
    }
    public void setSystemGestureExclusionRects(java.util.List<android.graphics.Rect> rects) {
        if (rects == null) {
            mGestureExclusionRects = java.util.Collections.emptyList();
        } else {
            java.util.ArrayList<android.graphics.Rect> copy =
                    new java.util.ArrayList<android.graphics.Rect>();
            for (android.graphics.Rect rect : rects) {
                if (rect != null) copy.add(new android.graphics.Rect(rect));
            }
            mGestureExclusionRects = copy;
        }
    }
    public void drawableHotspotChanged(float x, float y) {
        if (mThumb != null) mThumb.setHotspot(x, y);
        if (mTickMark != null) mTickMark.setHotspot(x, y);
    }
    protected void drawableStateChanged() {
        if (mThumb != null && mThumb.setState(getDrawableState())) invalidate();
        if (mTickMark != null && mTickMark.setState(getDrawableState())) invalidate();
    }
    public void jumpDrawablesToCurrentState() {
        if (mThumb != null) mThumb.jumpToCurrentState();
        if (mTickMark != null) mTickMark.jumpToCurrentState();
    }
    protected boolean verifyDrawable(Drawable who) { return who == mThumb || who == mTickMark; }
    public void onRtlPropertiesChanged(int layoutDirection) { }

    @Override protected synchronized void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (mThumb != null) {
            int width = getWidth() - getPaddingLeft() - getPaddingRight();
            int max = Math.max(1, getMax() - getMin());
            int x = getPaddingLeft() + width * (getProgress() - getMin()) / max;
            int h = mThumb.getIntrinsicHeight();
            mThumb.setBounds(x - mThumb.getIntrinsicWidth() / 2, (getHeight() - h) / 2,
                    x + mThumb.getIntrinsicWidth() / 2, (getHeight() + h) / 2);
            mThumb.draw(canvas);
        }
    }

    @Override protected synchronized void onMeasure(int widthSpec, int heightSpec) {
        super.onMeasure(widthSpec, heightSpec);
        if (mThumb != null) setMeasuredDimension(getMeasuredWidth(),
                Math.max(getMeasuredHeight(), mThumb.getIntrinsicHeight()));
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        if (!isEnabled()) return false;
        int width = Math.max(1, getWidth() - getPaddingLeft() - getPaddingRight());
        int value = getMin() + Math.round(Math.max(0f, Math.min(1f,
                (event.getX() - getPaddingLeft()) / (float) width))
                * (getMax() - getMin()));
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                mIsDragging = true;
                setProgress(value);
                return true;
            case MotionEvent.ACTION_MOVE:
                if (mIsDragging) setProgress(value);
                return mIsDragging;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                if (mIsDragging) setProgress(value);
                mIsDragging = false;
                return true;
            default:
                return false;
        }
    }

    @Override public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_DPAD_LEFT || keyCode == KeyEvent.KEYCODE_MINUS) {
            setProgress(Math.max(getMin(), getProgress() - mKeyProgressIncrement));
            return true;
        }
        if (keyCode == KeyEvent.KEYCODE_DPAD_RIGHT || keyCode == KeyEvent.KEYCODE_PLUS) {
            setProgress(Math.min(getMax(), getProgress() + mKeyProgressIncrement));
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }

    @Override public synchronized void setMax(int max) { super.setMax(max); }
    @Override public synchronized void setMin(int min) { super.setMin(min); }
    @Override public CharSequence getAccessibilityClassName() { return AbsSeekBar.class.getName(); }
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        if (mThumb != null) requestLayout();
    }
}
