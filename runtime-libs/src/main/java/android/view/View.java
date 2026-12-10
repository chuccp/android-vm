package android.view;

import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.Resources;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Outline;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.os.Build;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Parcel;
import android.os.Parcelable;
import android.util.AttributeSet;
import android.util.SparseArray;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.view.animation.Animation;
import android.view.autofill.AutofillValue;

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.Executor;

/**
 * Guest-owned implementation of the Android View base class.
 *
 * <p>Public and protected View state, callbacks, key/layout parameters,
 * measurement and listener dispatch are implemented here. Window traversal,
 * input registration, scheduling and scene invalidation use the narrow
 * {@link VmViewHost} seam.
 */
public class View implements Drawable.Callback, KeyEvent.Callback {
    public static final int VISIBLE = 0;
    public static final int INVISIBLE = 4;
    public static final int GONE = 8;
    public static final int NO_ID = -1;

    public static final int LAYOUT_DIRECTION_LTR = 0;
    public static final int LAYOUT_DIRECTION_RTL = 1;
    public static final int LAYOUT_DIRECTION_INHERIT = 2;
    public static final int LAYOUT_DIRECTION_LOCALE = 3;

    public static final int TEXT_DIRECTION_INHERIT = 0;
    public static final int TEXT_DIRECTION_FIRST_STRONG = 1;
    public static final int TEXT_DIRECTION_ANY_RTL = 2;
    public static final int TEXT_DIRECTION_LTR = 3;
    public static final int TEXT_DIRECTION_RTL = 4;
    public static final int TEXT_DIRECTION_LOCALE = 5;

    public static final int TEXT_ALIGNMENT_INHERIT = 0;
    public static final int TEXT_ALIGNMENT_GRAVITY = 1;
    public static final int TEXT_ALIGNMENT_TEXT_START = 2;
    public static final int TEXT_ALIGNMENT_TEXT_END = 3;
    public static final int TEXT_ALIGNMENT_CENTER = 4;
    public static final int TEXT_ALIGNMENT_VIEW_START = 5;
    public static final int TEXT_ALIGNMENT_VIEW_END = 6;

    public static final int SCROLL_AXIS_NONE = 0;
    public static final int SCROLL_AXIS_HORIZONTAL = 1;
    public static final int SCROLL_AXIS_VERTICAL = 2;

    public static final int FOCUS_BACKWARD = 0x00000001;
    public static final int FOCUS_FORWARD = 0x00000002;
    public static final int FOCUS_LEFT = 0x00000011;
    public static final int FOCUS_UP = 0x00000021;
    public static final int FOCUS_RIGHT = 0x00000042;
    public static final int FOCUS_DOWN = 0x00000082;

    public static final int OVER_SCROLL_ALWAYS = 0;
    public static final int OVER_SCROLL_IF_CONTENT_SCROLLS = 1;
    public static final int OVER_SCROLL_NEVER = 2;

    public static final int IMPORTANT_FOR_ACCESSIBILITY_AUTO = 0;
    public static final int IMPORTANT_FOR_ACCESSIBILITY_YES = 1;
    public static final int IMPORTANT_FOR_ACCESSIBILITY_NO = 2;
    public static final int IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS = 4;

    public static final int ACCESSIBILITY_LIVE_REGION_NONE = 0;
    public static final int ACCESSIBILITY_LIVE_REGION_POLITE = 1;
    public static final int ACCESSIBILITY_LIVE_REGION_ASSERTIVE = 2;

    public static final int SYSTEM_UI_FLAG_VISIBLE = 0;
    public static final int SYSTEM_UI_FLAG_LOW_PROFILE = 0x00000001;
    public static final int SYSTEM_UI_FLAG_HIDE_NAVIGATION = 0x00000002;
    public static final int SYSTEM_UI_FLAG_FULLSCREEN = 0x00000004;
    public static final int SYSTEM_UI_FLAG_LAYOUT_STABLE = 0x00000100;
    public static final int SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION = 0x00000200;
    public static final int SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN = 0x00000400;
    public static final int SYSTEM_UI_FLAG_IMMERSIVE = 0x00000800;
    public static final int SYSTEM_UI_FLAG_IMMERSIVE_STICKY = 0x00001000;
    public static final int SYSTEM_UI_FLAG_LIGHT_STATUS_BAR = 0x00002000;
    public static final int SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR = 0x00000010;

    public static final int DRAWING_CACHE_QUALITY_AUTO = 0;
    public static final int DRAWING_CACHE_QUALITY_LOW = 1;
    public static final int DRAWING_CACHE_QUALITY_HIGH = 2;
    public static final int KEEP_SCREEN_ON = 26;
    public static final int SCROLL_CAPTURE_HINT_AUTO = 0;

    private static final int[] EMPTY_STATE = new int[0];
    public static final int[] EMPTY_STATE_SET = EMPTY_STATE;
    public static final int[] ENABLED_STATE_SET = state(16842910);
    public static final int[] FOCUSED_STATE_SET = state(16842908);
    public static final int[] SELECTED_STATE_SET = state(16842913);
    public static final int[] PRESSED_STATE_SET = state(16842919);
    public static final int[] ACTIVATED_STATE_SET = state(16843518);
    public static final int[] HOVERED_STATE_SET = state(16843623);
    public static final int[] WINDOW_FOCUSED_STATE_SET = state(16842909);
    public static final int[] ENABLED_FOCUSED_STATE_SET = state(16842910, 16842908);
    public static final int[] ENABLED_SELECTED_STATE_SET = state(16842910, 16842913);
    public static final int[] PRESSED_ENABLED_STATE_SET = state(16842919, 16842910);
    public static final int[] SELECTED_PRESSED_STATE_SET = state(16842913, 16842919);
    public static final int[] FOCUSED_SELECTED_STATE_SET = state(16842908, 16842913);
    public static final int[] DRAG_ACCEPTED_STATE_SET = state(16843624);

    protected Context mContext;
    protected int mId = NO_ID;
    protected int mPaddingLeft;
    protected int mPaddingTop;
    protected int mPaddingRight;
    protected int mPaddingBottom;
    protected int mLeft;
    protected int mTop;
    protected int mRight;
    protected int mBottom;
    protected int mMeasuredWidth;
    protected int mMeasuredHeight;
    protected int mMeasuredState;
    protected int mBackgroundColor;
    protected int mVisibility = VISIBLE;
    protected ViewGroup.LayoutParams mLayoutParams;
    protected ViewParent mParent;
    protected Object mTag;
    protected float mAlpha = 1.0f;
    protected float mTranslationX;
    protected float mTranslationY;
    protected float mTranslationZ;
    protected float mScaleX = 1.0f;
    protected float mScaleY = 1.0f;
    protected float mRotationX;
    protected float mRotationY;
    protected float mPivotX;
    protected float mPivotY;
    protected float mCameraDistance;
    protected int mScrollX;
    protected int mScrollY;
    protected int mMinimumWidth;
    protected int mMinimumHeight;
    protected int mSystemUiVisibility;
    protected int mLayoutDirection = LAYOUT_DIRECTION_LTR;
    protected int mTextDirection = TEXT_DIRECTION_INHERIT;
    protected boolean mEnabled = true;
    protected boolean mFocusable;
    protected boolean mFocusableInTouchMode;
    protected boolean mClickable;
    protected boolean mLongClickable;
    protected boolean mPressed;
    protected boolean mHovered;
    protected boolean mSaveEnabled = true;
    protected boolean mNestedScrollingEnabled;
    protected boolean mKeepScreenOn;
    protected boolean mDrawingCacheEnabled;
    protected boolean mClipToOutline;
    protected boolean mFitsSystemWindows;
    protected boolean mAttachedToWindow;
    protected boolean mLayoutRequested;
    protected boolean mLaidOut;
    protected boolean mWillNotDraw;
    protected long mDrawingTime;

    private Drawable mBackground;
    private Object mAnimation;
    private ViewOverlay mOverlay;
    private ViewTreeObserver mViewTreeObserver;
    private ViewOutlineProvider mOutlineProvider;
    private OnClickListener mOnClickListener;
    private OnLongClickListener mOnLongClickListener;
    private OnTouchListener mOnTouchListener;
    private OnKeyListener mOnKeyListener;
    private OnFocusChangeListener mOnFocusChangeListener;
    private OnHoverListener mOnHoverListener;
    private OnGenericMotionListener mOnGenericMotionListener;
    private OnScrollChangeListener mOnScrollChangeListener;
    private OnContextClickListener mOnContextClickListener;
    private OnCapturedPointerListener mOnCapturedPointerListener;
    private OnDragListener mOnDragListener;
    private OnUnhandledKeyEventListener mOnUnhandledKeyEventListener;
    private OnCreateContextMenuListener mOnCreateContextMenuListener;
    private AccessibilityDelegate mAccessibilityDelegate;
    private TouchDelegate mTouchDelegate;
    private CharSequence mContentDescription;
    private CharSequence mTooltipText;
    private String[] mAutofillHints;
    private int mImportantForAutofill = 0;
    private int mLabelFor = NO_ID;
    private int mNextFocusUpId = NO_ID;
    private int mNextFocusDownId = NO_ID;
    private int mNextFocusLeftId = NO_ID;
    private int mNextFocusRightId = NO_ID;
    private SparseArray<Object> mKeyedTags;
    private final List<OnLayoutChangeListener> mOnLayoutChangeListeners = new ArrayList<>();
    private final List<OnAttachStateChangeListener> mOnAttachStateChangeListeners =
            new ArrayList<>();
    private final List<OnUnhandledKeyEventListener> mUnhandledKeyListeners = new ArrayList<>();
    private final Drawable.Callback mDrawableCallback = this;

    public View(Context context) {
        mContext = context;
        mMinimumWidth = 0;
        mMinimumHeight = 0;
    }

    public View(Context context, AttributeSet attrs) {
        this(context);
    }

    public View(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    public View(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        this(context);
    }

    private static int[] state(int... attrs) {
        return attrs;
    }

    public final Context getContext() {
        return mContext;
    }

    public Resources getResources() {
        return mContext == null ? null : mContext.getResources();
    }

    public int getId() {
        return mId;
    }

    public void setId(int id) {
        mId = id;
    }

    public Object getTag() {
        return mTag;
    }

    public void setTag(Object tag) {
        mTag = tag;
    }

    public Object getTag(int key) {
        return mKeyedTags == null ? null : mKeyedTags.get(key);
    }

    public void setTag(int key, Object tag) {
        if (key == 0) throw new IllegalArgumentException("The key must not be zero");
        if (mKeyedTags == null) mKeyedTags = new SparseArray<>();
        mKeyedTags.put(key, tag);
    }

    public ViewParent getParent() {
        return mParent;
    }

    public ViewParent getParentForAccessibility() {
        return mParent;
    }

    public View getRootView() {
        View root = this;
        while (root.mParent instanceof View) root = (View) root.mParent;
        return root;
    }

    public ViewGroup.LayoutParams getLayoutParams() {
        return mLayoutParams;
    }

    public void setLayoutParams(ViewGroup.LayoutParams params) {
        if (params == null) throw new NullPointerException("Layout parameters cannot be null");
        mLayoutParams = params;
        requestLayout();
    }

    public int getLeft() { return mLeft; }
    public int getTop() { return mTop; }
    public int getRight() { return mRight; }
    public int getBottom() { return mBottom; }
    public int getWidth() { return mRight - mLeft; }
    public int getHeight() { return mBottom - mTop; }
    public float getX() { return mLeft + mTranslationX; }
    public float getY() { return mTop + mTranslationY; }

    public void setX(float x) {
        setTranslationX(x - mLeft);
    }

    public void setY(float y) {
        setTranslationY(y - mTop);
    }

    public int getMeasuredWidth() { return mMeasuredWidth & 0x00ffffff; }
    public int getMeasuredHeight() { return mMeasuredHeight & 0x00ffffff; }
    public int getMeasuredState() { return (mMeasuredWidth & 0xff000000)
            | ((mMeasuredHeight >> 16) & 0x00ff0000); }
    public int getMeasuredWidthAndState() { return mMeasuredWidth; }
    public int getMeasuredHeightAndState() { return mMeasuredHeight; }

    public final void measure(int widthMeasureSpec, int heightMeasureSpec) {
        mLayoutRequested = false;
        onMeasure(widthMeasureSpec, heightMeasureSpec);
    }

    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        setMeasuredDimension(getDefaultSize(getSuggestedMinimumWidth(), widthMeasureSpec),
                getDefaultSize(getSuggestedMinimumHeight(), heightMeasureSpec));
    }

    protected final void setMeasuredDimension(int measuredWidth, int measuredHeight) {
        mMeasuredWidth = measuredWidth;
        mMeasuredHeight = measuredHeight;
    }

    public static int getDefaultSize(int size, int measureSpec) {
        int specMode = MeasureSpec.getMode(measureSpec);
        int specSize = MeasureSpec.getSize(measureSpec);
        return specMode == MeasureSpec.UNSPECIFIED ? size : specSize;
    }

    public void setMinimumWidth(int minWidth) {
        mMinimumWidth = Math.max(0, minWidth);
        requestLayout();
    }

    public void setMinimumHeight(int minHeight) {
        mMinimumHeight = Math.max(0, minHeight);
        requestLayout();
    }

    public int getMinimumWidth() {
        return mMinimumWidth;
    }

    public int getMinimumHeight() {
        return mMinimumHeight;
    }

    public int getSuggestedMinimumWidth() {
        int suggested = mMinimumWidth;
        if (mBackground != null) suggested = Math.max(suggested, mBackground.getMinimumWidth());
        return suggested;
    }

    public int getSuggestedMinimumHeight() {
        int suggested = mMinimumHeight;
        if (mBackground != null) suggested = Math.max(suggested, mBackground.getMinimumHeight());
        return suggested;
    }

    public void layout(int l, int t, int r, int b) {
        boolean changed = l != mLeft || t != mTop || r != mRight || b != mBottom;
        mLeft = l;
        mTop = t;
        mRight = r;
        mBottom = b;
        if (changed) {
            if (mBackground != null) mBackground.setBounds(0, 0, r - l, b - t);
            onLayout(changed, l, t, r, b);
            mLaidOut = true;
            dispatchOnLayoutChange();
        }
    }

    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
    }

    public void draw(Canvas canvas) {
        if (mVisibility != VISIBLE) return;
        int saveCount = canvas.save();
        if (mScrollX != 0 || mScrollY != 0) canvas.translate(-mScrollX, -mScrollY);
        drawBackground(canvas);
        onDraw(canvas);
        dispatchDraw(canvas);
        if (mOverlay != null) mOverlay.draw(canvas);
        canvas.restoreToCount(saveCount);
    }

    protected void drawBackground(Canvas canvas) {
        if (mBackground != null) {
            int scrollX = mScrollX;
            int scrollY = mScrollY;
            if (scrollX != 0 || scrollY != 0) {
                canvas.translate(scrollX, scrollY);
                mBackground.draw(canvas);
                canvas.translate(-scrollX, -scrollY);
            } else {
                mBackground.draw(canvas);
            }
        }
    }

    protected void dispatchDraw(Canvas canvas) {
    }

    protected void onDraw(Canvas canvas) {
    }

    public void invalidate() {
        VmViewHost.invalidate(this);
    }

    public void invalidate(int l, int t, int r, int b) {
        invalidate();
    }

    public void invalidate(Rect dirty) {
        invalidate();
    }

    public void postInvalidate() {
        post(new Runnable() {
            @Override public void run() { invalidate(); }
        });
    }

    public void postInvalidateDelayed(long delayMilliseconds) {
        postDelayed(new Runnable() {
            @Override public void run() { invalidate(); }
        }, delayMilliseconds);
    }

    public void requestLayout() {
        if (!mLayoutRequested) {
            mLayoutRequested = true;
            VmViewHost.requestLayout(this);
        }
    }

    public boolean isLayoutRequested() {
        return mLayoutRequested;
    }

    public boolean isLayoutDirectionResolved() { return true; }
    public boolean isTextDirectionResolved() { return true; }
    public boolean isTextAlignmentResolved() { return true; }
    public boolean canResolveLayoutDirection() { return true; }
    public boolean canResolveTextDirection() { return true; }
    public boolean canResolveTextAlignment() { return true; }
    public int getLayoutDirection() { return mLayoutDirection; }
    public int getRawLayoutDirection() { return mLayoutDirection; }
    public int getTextDirection() { return mTextDirection; }
    public int getRawTextDirection() { return mTextDirection; }
    public int getTextAlignment() { return TEXT_ALIGNMENT_GRAVITY; }

    public void setLayoutDirection(int layoutDirection) {
        if (layoutDirection < LAYOUT_DIRECTION_LTR || layoutDirection > LAYOUT_DIRECTION_LOCALE) {
            throw new IllegalArgumentException("Invalid layout direction " + layoutDirection);
        }
        if (mLayoutDirection != layoutDirection) {
            mLayoutDirection = layoutDirection;
            requestLayout();
            invalidate();
        }
    }

    public void setTextDirection(int textDirection) {
        mTextDirection = textDirection;
        requestLayout();
        invalidate();
    }

    public int getVisibility() {
        return mVisibility;
    }

    public void setVisibility(int visibility) {
        if (mVisibility == visibility) return;
        mVisibility = visibility;
        if (mParent instanceof ViewGroup) {
            ((ViewGroup) mParent).onChildVisibilityChanged(this, visibility);
        }
        onVisibilityChanged(this, visibility);
        invalidate();
        requestLayout();
    }

    protected void onVisibilityChanged(View changedView, int visibility) {
    }

    public boolean isShown() {
        View current = this;
        while (current != null) {
            if (current.mVisibility != VISIBLE) return false;
            current = current.mParent instanceof View ? (View) current.mParent : null;
        }
        return true;
    }

    public void setAlpha(float alpha) {
        if (alpha < 0f) alpha = 0f;
        if (alpha > 1f) alpha = 1f;
        if (mAlpha != alpha) {
            mAlpha = alpha;
            invalidate();
        }
    }

    public float getAlpha() { return mAlpha; }
    public void setTranslationX(float value) { if (mTranslationX != value) { mTranslationX = value; invalidate(); } }
    public void setTranslationY(float value) { if (mTranslationY != value) { mTranslationY = value; invalidate(); } }
    public void setTranslationZ(float value) { if (mTranslationZ != value) { mTranslationZ = value; invalidate(); } }
    public float getTranslationX() { return mTranslationX; }
    public float getTranslationY() { return mTranslationY; }
    public float getTranslationZ() { return mTranslationZ; }
    public void setScaleX(float value) { if (mScaleX != value) { mScaleX = value; invalidate(); } }
    public void setScaleY(float value) { if (mScaleY != value) { mScaleY = value; invalidate(); } }
    public float getScaleX() { return mScaleX; }
    public float getScaleY() { return mScaleY; }
    public void setRotation(float value) { if (getRotation() != value) { VmViewHost.setRotation(this, value); invalidate(); } }
    public float getRotation() { return VmViewHost.getRotation(this); }
    public void setRotationX(float value) { mRotationX = value; invalidate(); }
    public void setRotationY(float value) { mRotationY = value; invalidate(); }
    public float getRotationX() { return mRotationX; }
    public float getRotationY() { return mRotationY; }
    public void setPivotX(float value) { mPivotX = value; invalidate(); }
    public void setPivotY(float value) { mPivotY = value; invalidate(); }
    public float getPivotX() { return mPivotX == 0f ? getWidth() / 2f : mPivotX; }
    public float getPivotY() { return mPivotY == 0f ? getHeight() / 2f : mPivotY; }
    public void setCameraDistance(float distance) { mCameraDistance = distance; invalidate(); }
    public float getCameraDistance() { return mCameraDistance; }
    public void setElevation(float elevation) { setTranslationZ(elevation); }
    public float getElevation() { return mTranslationZ; }
    public float getZ() { return getTranslationZ(); }
    public void setZ(float z) { setTranslationZ(z); }

    public void getMatrix(Matrix matrix) {
        if (matrix == null) return;
        Matrix scale = new Matrix();
        scale.setScale(mScaleX, mScaleY, getPivotX(), getPivotY());
        Matrix rotation = new Matrix();
        rotation.setRotate(getRotation(), getPivotX(), getPivotY());
        Matrix transform = new Matrix();
        transform.setConcat(scale, rotation);
        Matrix translated = new Matrix();
        translated.setTranslate(mTranslationX, mTranslationY);
        matrix.setConcat(translated, transform);
    }

    public int getScrollX() { return mScrollX; }
    public int getScrollY() { return mScrollY; }

    public void setScrollX(int value) {
        if (mScrollX != value) {
            mScrollX = value;
            onScrollChanged(mScrollX, mScrollY, mScrollX, mScrollY);
            invalidate();
        }
    }

    public void setScrollY(int value) {
        if (mScrollY != value) {
            mScrollY = value;
            onScrollChanged(mScrollX, mScrollY, mScrollX, mScrollY);
            invalidate();
        }
    }

    public void scrollTo(int x, int y) {
        int oldX = mScrollX;
        int oldY = mScrollY;
        if (oldX != x || oldY != y) {
            mScrollX = x;
            mScrollY = y;
            onScrollChanged(x, y, oldX, oldY);
            invalidate();
        }
    }

    public void scrollBy(int x, int y) {
        scrollTo(mScrollX + x, mScrollY + y);
    }

    protected boolean overScrollBy(int deltaX, int deltaY, int scrollX, int scrollY,
                                   int scrollRangeX, int scrollRangeY, int maxOverScrollX,
                                   int maxOverScrollY, boolean isTouchEvent) {
        int newScrollX = scrollX + deltaX;
        int newScrollY = scrollY + deltaY;
        newScrollX = Math.max(-maxOverScrollX, Math.min(newScrollX,
                Math.max(-maxOverScrollX, scrollRangeX - getWidth() + maxOverScrollX)));
        newScrollY = Math.max(-maxOverScrollY, Math.min(newScrollY,
                Math.max(-maxOverScrollY, scrollRangeY - getHeight() + maxOverScrollY)));
        boolean clampedX = newScrollX != scrollX + deltaX;
        boolean clampedY = newScrollY != scrollY + deltaY;
        onOverScrolled(newScrollX, newScrollY, clampedX, clampedY);
        return clampedX || clampedY;
    }

    protected void onOverScrolled(int scrollX, int scrollY, boolean clampedX,
                                  boolean clampedY) {
        scrollTo(scrollX, scrollY);
    }

    protected void onScrollChanged(int l, int t, int oldl, int oldt) {
        if (mViewTreeObserver != null) mViewTreeObserver.dispatchOnScrollChanged();
    }

    public boolean awakenScrollBars() {
        return true;
    }

    public void setOnClickListener(OnClickListener listener) {
        if (!mClickable) mClickable = true;
        mOnClickListener = listener;
        VmViewHost.setClickableListener(this, listener);
    }

    public boolean hasOnClickListeners() {
        return mOnClickListener != null;
    }

    public void setOnLongClickListener(OnLongClickListener listener) {
        if (!mLongClickable) mLongClickable = true;
        mOnLongClickListener = listener;
        VmViewHost.setLongClickableListener(this, listener);
    }

    public boolean performClick() {
        if (!mEnabled) return false;
        sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_CLICKED);
        if (mOnClickListener != null) mOnClickListener.onClick(this);
        return true;
    }

    public boolean performLongClick() {
        if (!mEnabled) return false;
        sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_LONG_CLICKED);
        boolean handled = mOnLongClickClickListener(mOnLongClickListener);
        if (handled) performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
        return handled;
    }

    private boolean mOnLongClickClickListener(OnLongClickListener listener) {
        return listener != null && listener.onLongClick(this);
    }

    public boolean performHapticFeedback(int feedbackConstant) {
        return false;
    }

    public void setOnTouchListener(OnTouchListener listener) { mOnTouchListener = listener; }
    public OnTouchListener getOnTouchListener() { return mOnTouchListener; }
    public void setOnKeyListener(OnKeyListener listener) { mOnKeyListener = listener; }
    public OnKeyListener getOnKeyListener() { return mOnKeyListener; }
    public void setOnHoverListener(OnHoverListener listener) { mOnHoverListener = listener; }
    public OnHoverListener getOnHoverListener() { return mOnHoverListener; }
    public void setOnGenericMotionListener(OnGenericMotionListener listener) { mOnGenericMotionListener = listener; }
    public OnGenericMotionListener getOnGenericMotionListener() { return mOnGenericMotionListener; }
    public void setOnContextClickListener(OnContextClickListener listener) { mOnContextClickListener = listener; }
    public OnContextClickListener getOnContextClickListener() { return mOnContextClickListener; }
    public void setOnCapturedPointerListener(OnCapturedPointerListener listener) { mOnCapturedPointerListener = listener; }
    public OnCapturedPointerListener getOnCapturedPointerListener() { return mOnCapturedPointerListener; }
    public void setOnDragListener(OnDragListener listener) { mOnDragListener = listener; }
    public OnDragListener getOnDragListener() { return mOnDragListener; }
    public void setOnCreateContextMenuListener(OnCreateContextMenuListener listener) { mOnCreateContextMenuListener = listener; }
    public OnCreateContextMenuListener getOnCreateContextMenuListener() { return mOnCreateContextMenuListener; }
    public void setOnScrollChangeListener(OnScrollChangeListener listener) { mOnScrollChangeListener = listener; }
    public OnScrollChangeListener getOnScrollChangeListener() { return mOnScrollChangeListener; }

    public boolean dispatchTouchEvent(MotionEvent event) {
        if (!mEnabled) return false;
        if (mOnTouchListener != null && mOnTouchListener.onTouch(this, event)) return true;
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            if (isClickable()) setPressed(true);
        } else if (action == MotionEvent.ACTION_UP) {
            boolean clicked = isClickable() && performClick();
            setPressed(false);
            if (clicked) return true;
        } else if (action == MotionEvent.ACTION_CANCEL) {
            setPressed(false);
        }
        return onTouchEvent(event);
    }

    public boolean onTouchEvent(MotionEvent event) {
        if (event.getActionMasked() == MotionEvent.ACTION_UP && isClickable()) {
            performClick();
            return true;
        }
        return isClickable() || event.getActionMasked() == MotionEvent.ACTION_DOWN;
    }

    public boolean dispatchKeyEvent(KeyEvent event) {
        if (mOnKeyListener != null && mOnKeyListener.onKey(this, event.getKeyCode(), event)) {
            return true;
        }
        return event.dispatch(this);
    }

    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        return mOnGenericMotionListener != null
                && mOnGenericMotionListener.onGenericMotion(this, event);
    }

    public boolean onKeyDown(int keyCode, KeyEvent event) { return false; }
    public boolean onKeyLongPress(int keyCode, KeyEvent event) { return false; }
    public boolean onKeyUp(int keyCode, KeyEvent event) { return false; }
    public boolean onKeyMultiple(int keyCode, int repeatCount, KeyEvent event) { return false; }

    public void setFocusable(boolean focusable) { mFocusable = focusable; }
    public void setFocusable(int focusable) { mFocusable = focusable != 0; }
    public boolean isFocusable() { return mFocusable; }
    public void setFocusableInTouchMode(boolean focusable) { mFocusableInTouchMode = focusable; }
    public boolean isFocusableInTouchMode() { return mFocusableInTouchMode; }
    public boolean isFocused() { return VmViewHost.isFocused(this); }
    public boolean hasFocus() { return isFocused(); }
    public boolean hasFocusable() {
        return mVisibility == VISIBLE && mEnabled && mFocusable;
    }
    public final boolean requestFocus() { return requestFocus(FOCUS_DOWN); }
    public final boolean requestFocus(int direction) { return requestFocus(direction, null); }
    public boolean requestFocus(int direction, Rect previouslyFocusedRect) {
        return mEnabled && mFocusable && VmViewHost.requestFocus(this, direction,
                previouslyFocusedRect);
    }

    public void clearFocus() {
        if (isFocused()) {
            VmViewHost.clearFocus(this);
            onFocusChanged(false, FOCUS_DOWN, null);
        }
    }

    protected void onFocusChanged(boolean gainFocus, int direction,
                                  Rect previouslyFocusedRect) {
        if (mOnFocusChangeListener != null) {
            mOnFocusChangeListener.onFocusChange(this, gainFocus);
        }
        if (mViewTreeObserver != null && mViewTreeObserver.isAlive()) {
            mViewTreeObserver.dispatchOnGlobalFocusChange(gainFocus ? null : this,
                    gainFocus ? this : null);
        }
        refreshDrawableState();
    }

    public void setOnFocusChangeListener(OnFocusChangeListener listener) {
        mOnFocusChangeListener = listener;
    }

    public OnFocusChangeListener getOnFocusChangeListener() {
        return mOnFocusChangeListener;
    }

    public void setNextFocusUpId(int id) { mNextFocusUpId = id; }
    public void setNextFocusDownId(int id) { mNextFocusDownId = id; }
    public void setNextFocusLeftId(int id) { mNextFocusLeftId = id; }
    public void setNextFocusRightId(int id) { mNextFocusRightId = id; }
    public int getNextFocusUpId() { return mNextFocusUpId; }
    public int getNextFocusDownId() { return mNextFocusDownId; }
    public int getNextFocusLeftId() { return mNextFocusLeftId; }
    public int getNextFocusRightId() { return mNextFocusRightId; }

    public void setEnabled(boolean enabled) {
        if (mEnabled != enabled) {
            mEnabled = enabled;
            VmViewHost.setEnabled(this, enabled);
            refreshDrawableState();
            invalidate();
        }
    }

    public boolean isEnabled() { return mEnabled; }
    public void setClickable(boolean clickable) { mClickable = clickable; }
    public boolean isClickable() { return mClickable || mOnClickListener != null; }
    public void setLongClickable(boolean longClickable) { mLongClickable = longClickable; }
    public boolean isLongClickable() { return mLongClickable || mOnLongClickListener != null; }
    public void setPressed(boolean pressed) {
        if (mPressed != pressed) {
            mPressed = pressed;
            refreshDrawableState();
            invalidate();
        }
    }
    public boolean isPressed() { return mPressed; }
    public void setSelected(boolean selected) {
        VmViewHost.setSelected(this, selected);
        refreshDrawableState();
    }
    public boolean isSelected() { return VmViewHost.isSelected(this); }
    public void setActivated(boolean activated) {
        VmViewHost.setActivated(this, activated);
        refreshDrawableState();
    }
    public boolean isActivated() { return VmViewHost.isActivated(this); }
    public void setHovered(boolean hovered) { mHovered = hovered; }
    public boolean isHovered() { return mHovered; }
    public void setSoundEffectsEnabled(boolean enabled) { }
    public boolean isSoundEffectsEnabled() { return true; }
    public void setHapticFeedbackEnabled(boolean enabled) { }
    public boolean isHapticFeedbackEnabled() { return true; }
    public void setSaveEnabled(boolean enabled) { mSaveEnabled = enabled; }
    public boolean isSaveEnabled() { return mSaveEnabled; }
    public void setSaveFromParentEnabled(boolean enabled) { mSaveEnabled = enabled; }
    public boolean isSaveFromParentEnabled() { return mSaveEnabled; }
    public void setNestedScrollingEnabled(boolean enabled) { mNestedScrollingEnabled = enabled; }
    public boolean isNestedScrollingEnabled() { return mNestedScrollingEnabled; }
    public void setKeepScreenOn(boolean keepScreenOn) { mKeepScreenOn = keepScreenOn; }
    public boolean getKeepScreenOn() { return mKeepScreenOn; }
    public void setDrawingCacheEnabled(boolean enabled) { mDrawingCacheEnabled = enabled; }
    public boolean isDrawingCacheEnabled() { return mDrawingCacheEnabled; }
    public void setClipToOutline(boolean clipToOutline) { mClipToOutline = clipToOutline; invalidate(); }
    public boolean getClipToOutline() { return mClipToOutline; }
    public void setFilterTouchesWhenObscured(boolean enabled) { }
    public boolean getFilterTouchesWhenObscured() { return false; }
    public void setDuplicateParentStateEnabled(boolean enabled) { }
    public boolean isDuplicateParentStateEnabled() { return false; }

    public void setPadding(int left, int top, int right, int bottom) {
        mPaddingLeft = left;
        mPaddingTop = top;
        mPaddingRight = right;
        mPaddingBottom = bottom;
        requestLayout();
        invalidate();
    }

    public void setPaddingRelative(int start, int top, int end, int bottom) {
        setPadding(start, top, end, bottom);
    }

    public int getPaddingLeft() { return mPaddingLeft; }
    public int getPaddingTop() { return mPaddingTop; }
    public int getPaddingRight() { return mPaddingRight; }
    public int getPaddingBottom() { return mPaddingBottom; }
    public int getPaddingStart() { return getPaddingLeft(); }
    public int getPaddingEnd() { return getPaddingRight(); }
    public boolean isPaddingRelative() { return false; }

    public void setBackground(Drawable background) {
        if (mBackground == background) return;
        if (mBackground != null) {
            mBackground.setCallback(null);
            mBackground.unscheduleSelf(null);
        }
        mBackground = background;
        if (background != null) {
            background.setCallback(mDrawableCallback);
            background.setBounds(0, 0, getWidth(), getHeight());
            if (background.isStateful()) background.setState(getDrawableState());
        }
        VmViewHost.setBackground(this, background);
        requestLayout();
        invalidate();
    }

    public void setBackgroundDrawable(Drawable background) {
        setBackground(background);
    }

    public Drawable getBackground() {
        Drawable host = VmViewHost.getBackground(this);
        return host != null ? host : mBackground;
    }

    public void setBackgroundColor(int color) {
        mBackgroundColor = color;
        setBackground(new ColorDrawable(color));
    }

    public void setBackgroundResource(int resid) {
        VmViewHost.setBackgroundResource(this, resid);
        Drawable drawable = resid == 0 || mContext == null ? null : mContext.getDrawable(resid);
        setBackground(drawable);
    }

    public void setBackgroundTintList(ColorStateList tint) {
        if (mBackground != null) mBackground.setTintList(tint);
    }

    public ColorStateList getBackgroundTintList() { return null; }
    public void setBackgroundTintMode(android.graphics.PorterDuff.Mode tintMode) {
        if (mBackground != null) mBackground.setTintMode(tintMode);
    }
    public android.graphics.PorterDuff.Mode getBackgroundTintMode() { return null; }

    public void refreshDrawableState() {
        if (mBackground != null && mBackground.isStateful()) {
            mBackground.setState(getDrawableState());
        }
    }

    public final int[] getDrawableState() {
        int count = 0;
        if (mEnabled) count++;
        if (isFocused()) count++;
        if (isSelected()) count++;
        if (isActivated()) count++;
        if (mPressed) count++;
        if (mHovered) count++;
        if (count == 0) return EMPTY_STATE_SET;
        int[] states = new int[count];
        int index = 0;
        if (mEnabled) states[index++] = 16842910;
        if (isFocused()) states[index++] = 16842908;
        if (isSelected()) states[index++] = 16842913;
        if (isActivated()) states[index++] = 16843518;
        if (mPressed) states[index++] = 16842919;
        if (mHovered) states[index++] = 16843623;
        return states;
    }

    public ViewOverlay getOverlay() {
        if (mOverlay == null) mOverlay = new ViewOverlay();
        return mOverlay;
    }

    public ViewTreeObserver getViewTreeObserver() {
        if (mViewTreeObserver == null) mViewTreeObserver = new ViewTreeObserver();
        return mViewTreeObserver;
    }

    public void addOnAttachStateChangeListener(OnAttachStateChangeListener listener) {
        if (listener != null && !mOnAttachStateChangeListeners.contains(listener)) {
            mOnAttachStateChangeListeners.add(listener);
        }
    }

    public void removeOnAttachStateChangeListener(OnAttachStateChangeListener listener) {
        mOnAttachStateChangeListeners.remove(listener);
    }

    public void addOnLayoutChangeListener(OnLayoutChangeListener listener) {
        if (listener != null && !mOnLayoutChangeListeners.contains(listener)) {
            mOnLayoutChangeListeners.add(listener);
        }
    }

    public void removeOnLayoutChangeListener(OnLayoutChangeListener listener) {
        mOnLayoutChangeListeners.remove(listener);
    }

    private void dispatchOnLayoutChange() {
        for (OnLayoutChangeListener listener : new ArrayList<>(mOnLayoutChangeListeners)) {
            listener.onLayoutChange(this, mLeft, mTop, mRight, mBottom,
                    mLeft, mTop, mRight, mBottom);
        }
    }

    void dispatchAttachedToWindow() {
        if (mAttachedToWindow) return;
        mAttachedToWindow = true;
        onAttachedToWindow();
        if (mViewTreeObserver != null) mViewTreeObserver.dispatchOnWindowAttach(true);
        for (OnAttachStateChangeListener listener
                : new ArrayList<>(mOnAttachStateChangeListeners)) {
            listener.onViewAttachedToWindow(this);
        }
    }

    void dispatchDetachedFromWindow() {
        if (!mAttachedToWindow) return;
        onDetachedFromWindow();
        if (mViewTreeObserver != null) mViewTreeObserver.dispatchOnWindowAttach(false);
        for (OnAttachStateChangeListener listener
                : new ArrayList<>(mOnAttachStateChangeListeners)) {
            listener.onViewDetachedFromWindow(this);
        }
        mAttachedToWindow = false;
    }

    public boolean isAttachedToWindow() { return mAttachedToWindow; }
    public boolean isLaidOut() { return mLaidOut; }
    protected void onAttachedToWindow() { }
    protected void onDetachedFromWindow() { }
    protected void onSizeChanged(int w, int h, int oldw, int oldh) { }
    public void onVisibilityAggregated(boolean isVisible) { }
    protected void onFinishInflate() { }
    protected Parcelable onSaveInstanceState() { return BaseSavedState.EMPTY_STATE; }
    protected void onRestoreInstanceState(Parcelable state) { }
    public void onWindowFocusChanged(boolean hasWindowFocus) { }
    public void onWindowVisibilityChanged(int visibility) { }
    public boolean hasWindowFocus() { return VmViewHost.hasWindowFocus(this); }

    public void dispatchWindowFocusChanged(boolean hasFocus) {
        onWindowFocusChanged(hasFocus);
        if (mViewTreeObserver != null) {
            mViewTreeObserver.dispatchOnWindowFocusChange(hasFocus);
        }
    }

    public IBinder getWindowToken() { return null; }
    public IBinder getApplicationWindowToken() { return null; }
    public void onFinishTemporaryDetach() { }
    public void onStartTemporaryDetach() { }

    public ViewPropertyAnimator animate() {
        return new ViewPropertyAnimator(this);
    }

    public void setAnimation(Animation animation) {
        mAnimation = animation;
        VmViewHost.startAnimation(this, animation);
    }

    public Animation getAnimation() {
        return (Animation) mAnimation;
    }

    public void startAnimation(Animation animation) {
        setAnimation(animation);
    }

    public void clearAnimation() {
        mAnimation = null;
        VmViewHost.clearAnimation(this);
    }

    public boolean post(Runnable action) {
        return VmViewHost.post(this, action, 0L, false);
    }

    public boolean postDelayed(Runnable action, long delayMillis) {
        return VmViewHost.post(this, action, delayMillis, false);
    }

    public void postOnAnimation(Runnable action) {
        VmViewHost.post(this, action, 0L, true);
    }

    public void postOnAnimationDelayed(Runnable action, long delayMillis) {
        VmViewHost.post(this, action, delayMillis, true);
    }

    public boolean removeCallbacks(Runnable action) {
        return VmViewHost.removeCallbacks(this, action);
    }

    public View findViewById(int id) {
        return id == NO_ID || mId != id ? null : this;
    }

    public <T extends View> T findViewWithTag(Object tag) {
        return this == null || mTag != tag ? null : (T) this;
    }

    public void setContentDescription(CharSequence description) {
        mContentDescription = description;
        VmViewHost.setContentDescription(this, description);
        if (mViewTreeObserver != null) mViewTreeObserver.dispatchOnGlobalLayout();
    }

    public CharSequence getContentDescription() {
        CharSequence host = VmViewHost.getContentDescription(this);
        return host != null ? host : mContentDescription;
    }

    public void setTooltipText(CharSequence tooltipText) { mTooltipText = tooltipText; }
    public CharSequence getTooltipText() { return mTooltipText; }
    public void setAutofillHints(String... hints) { mAutofillHints = hints == null ? null : hints.clone(); }
    public String[] getAutofillHints() { return mAutofillHints == null ? null : mAutofillHints.clone(); }
    public void setImportantForAutofill(int mode) { mImportantForAutofill = mode; }
    public int getImportantForAutofill() { return mImportantForAutofill; }
    public void setLabelFor(int id) { mLabelFor = id; }
    public int getLabelFor() { return mLabelFor; }

    public void setImportantForAccessibility(int mode) {
        VmViewHost.setImportantForAccessibility(this, mode);
    }

    public int getImportantForAccessibility() {
        return VmViewHost.getImportantForAccessibility(this);
    }

    public void setAccessibilityLiveRegion(int mode) {
        VmViewHost.setAccessibilityLiveRegion(this, mode);
    }

    public int getAccessibilityLiveRegion() {
        return VmViewHost.getAccessibilityLiveRegion(this);
    }

    public void setAccessibilityDelegate(AccessibilityDelegate delegate) {
        mAccessibilityDelegate = delegate;
    }

    public AccessibilityDelegate getAccessibilityDelegate() {
        return mAccessibilityDelegate;
    }

    public void announceForAccessibility(CharSequence text) {
        sendAccessibilityEvent(AccessibilityEvent.TYPE_ANNOUNCEMENT);
    }

    public void sendAccessibilityEvent(int eventType) {
        if (mAccessibilityDelegate != null) {
            mAccessibilityDelegate.sendAccessibilityEvent(this, eventType);
        }
    }

    public void sendAccessibilityEventUnchecked(AccessibilityEvent event) {
        if (mAccessibilityDelegate != null) {
            mAccessibilityDelegate.sendAccessibilityEventUnchecked(this, event);
        }
    }

    public void setAccessibilityPaneTitle(CharSequence accessibilityPaneTitle) {
        setContentDescription(accessibilityPaneTitle);
    }

    public AccessibilityNodeInfo createAccessibilityNodeInfo() {
        if (mAccessibilityDelegate != null) {
            return mAccessibilityDelegate.createAccessibilityNodeInfo(this);
        }
        AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(this);
        onInitializeAccessibilityNodeInfo(info);
        return info;
    }

    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        if (info == null) return;
        info.setSource(this);
        info.setBoundsInParent(new Rect(mLeft, mTop, mRight, mBottom));
        info.setContentDescription(getContentDescription());
        info.setClickable(isClickable());
        info.setEnabled(isEnabled());
        info.setSelected(isSelected());
        info.setVisibleToUser(isShown());
    }

    public void onInitializeAccessibilityEvent(AccessibilityEvent event) {
        if (event == null) return;
        event.setSource(this);
        event.setClassName(getClass().getName());
        event.setEnabled(isEnabled());
        event.setContentDescription(getContentDescription());
    }

    public void setTouchDelegate(TouchDelegate delegate) { mTouchDelegate = delegate; }
    public TouchDelegate getTouchDelegate() { return mTouchDelegate; }

    public boolean requestPointerCapture() { return false; }
    public void releasePointerCapture() { }
    public boolean hasPointerCapture() { return false; }

    public void setSystemUiVisibility(int visibility) { mSystemUiVisibility = visibility; }
    public int getSystemUiVisibility() { return mSystemUiVisibility; }
    public WindowInsetsController getWindowInsetsController() { return new WindowInsetsControllerImpl(); }
    public WindowInsets getRootWindowInsets() { return VmViewHost.getRootWindowInsets(this); }
    public void setOnApplyWindowInsetsListener(OnApplyWindowInsetsListener listener) {
        VmViewHost.setOnApplyWindowInsetsListener(this, listener);
    }
    public void requestApplyInsets() { VmViewHost.requestApplyInsets(this); }
    public void requestFitSystemWindows() {
        if (mParent != null) mParent.requestFitSystemWindows();
    }
    public WindowInsets onApplyWindowInsets(WindowInsets insets) { return insets; }
    public void setFitsSystemWindows(boolean fitSystemWindows) {
        mFitsSystemWindows = fitSystemWindows;
        VmViewHost.setFitsSystemWindows(this, fitSystemWindows);
    }
    public boolean getFitsSystemWindows() {
        return mFitsSystemWindows || VmViewHost.getFitsSystemWindows(this);
    }

    public void setOutlineProvider(ViewOutlineProvider provider) {
        mOutlineProvider = provider;
        invalidateOutline();
    }

    public ViewOutlineProvider getOutlineProvider() {
        return mOutlineProvider;
    }

    public void invalidateOutline() { invalidate(); }
    public void getOutline(Outline outline) { }

    public boolean isInEditMode() { return false; }
    public boolean isHardwareAccelerated() { return true; }
    public CharSequence getAccessibilityClassName() { return View.class.getName(); }

    public void getDrawingRect(Rect outRect) {
        if (outRect != null) outRect.set(0, 0, getWidth(), getHeight());
    }

    public void getHitRect(Rect outRect) {
        if (outRect != null) outRect.set(mLeft, mTop, mRight, mBottom);
    }

    public boolean getLocalVisibleRect(Rect r) {
        if (r == null) return false;
        r.set(0, 0, getWidth(), getHeight());
        return getWidth() > 0 && getHeight() > 0;
    }

    public boolean getGlobalVisibleRect(Rect r) {
        if (r == null) return false;
        r.set(0, 0, getWidth(), getHeight());
        return getWidth() > 0 && getHeight() > 0;
    }

    public void getLocationOnScreen(int[] outLocation) {
        getLocationInWindow(outLocation);
    }

    public void getLocationInWindow(int[] outLocation) {
        if (outLocation == null || outLocation.length < 2) return;
        int left = 0;
        int top = 0;
        View current = this;
        while (current != null) {
            left += current.mLeft - current.mScrollX;
            top += current.mTop - current.mScrollY;
            current = current.mParent instanceof View ? (View) current.mParent : null;
        }
        outLocation[0] = left;
        outLocation[1] = top;
    }

    public boolean isOpaque() { return false; }
    public boolean canScrollHorizontally(int direction) { return false; }
    public boolean canScrollVertically(int direction) { return false; }
    public int getAutofillType() { return 0; }
    public AutofillValue getAutofillValue() { return null; }
    public void autofill(AutofillValue value) { }
    public int getDrawingCacheQuality() { return DRAWING_CACHE_QUALITY_AUTO; }
    public void setDrawingCacheQuality(int quality) { }
    public void destroyDrawingCache() { }
    public boolean isInTouchMode() { return true; }
    public Object getViewRootImpl() { return null; }

    public void setTransitionName(String transitionName) { }
    public String getTransitionName() { return null; }
    public void setScrollBarStyle(int style) { }
    public int getScrollBarStyle() { return 0; }
    public void setVerticalScrollBarEnabled(boolean enabled) { }
    public void setHorizontalScrollBarEnabled(boolean enabled) { }
    public boolean isVerticalScrollBarEnabled() { return false; }
    public boolean isHorizontalScrollBarEnabled() { return false; }
    public void setScrollbarFadingEnabled(boolean fadeScrollbars) { }
    public boolean isScrollbarFadingEnabled() { return true; }
    public void setDescendantFocusability(int focusability) { }
    public int getDescendantFocusability() { return 0x00060000; }
    public void setWillNotDraw(boolean willNotDraw) { mWillNotDraw = willNotDraw; }
    public boolean willNotDraw() { return mWillNotDraw; }
    public void setWillNotCacheDrawing(boolean willNotCacheDrawing) { }
    public boolean willNotCacheDrawing() { return false; }
    public void setMotionEventSplittingEnabled(boolean split) { }
    public boolean isMotionEventSplittingEnabled() { return false; }
    public void saveAttributeDataForStyleable(Context context, int[] styleable,
                                              AttributeSet attrs, android.content.res.TypedArray ta,
                                              int defStyleAttr, int defStyleRes) { }

    public static int combineMeasuredStates(int curState, int newState) { return curState | newState; }

    public static int resolveSize(int size, int measureSpec) {
        return resolveSizeAndState(size, measureSpec, 0) & 0x00ffffff;
    }

    public static int resolveSizeAndState(int size, int measureSpec, int childMeasuredState) {
        int specMode = MeasureSpec.getMode(measureSpec);
        int specSize = MeasureSpec.getSize(measureSpec);
        int result;
        if (specMode == MeasureSpec.AT_MOST) {
            result = size < specSize ? size : specSize;
        } else if (specMode == MeasureSpec.EXACTLY) {
            result = specSize;
        } else {
            result = size;
        }
        int state = specSize == 0 && specMode != MeasureSpec.UNSPECIFIED ? 0x01000000 : 0;
        if (result < size) state |= 0x02000000 | (childMeasuredState & 0xff000000);
        return result | state;
    }

    private static int sNextGeneratedId = 0x00ffffff;

    public static int generateViewId() {
        synchronized (View.class) {
            do {
                sNextGeneratedId--;
                if (sNextGeneratedId == 0) sNextGeneratedId = 0x00ffffff;
            } while (sNextGeneratedId == 0);
            return sNextGeneratedId;
        }
    }

    @Override
    public void invalidateDrawable(Drawable who) {
        if (who == mBackground) invalidate();
    }

    @Override
    public void scheduleDrawable(Drawable who, Runnable what, long when) {
        postDelayed(what, Math.max(0L, when - android.os.SystemClock.uptimeMillis()));
    }

    @Override
    public void unscheduleDrawable(Drawable who, Runnable what) {
        removeCallbacks(what);
    }

    public boolean showContextMenu() {
        return mParent != null && mParent.showContextMenuForChild(this);
    }

    public boolean showContextMenu(float x, float y) {
        return mParent != null && mParent.showContextMenuForChild(this, x, y);
    }

    public void bringToFront() {
        if (mParent instanceof ViewGroup) ((ViewGroup) mParent).bringChildToFront(this);
    }

    public static final class MeasureSpec {
        public static final int UNSPECIFIED = 0;
        public static final int EXACTLY = 0x40000000;
        public static final int AT_MOST = 0x80000000;

        public static int makeMeasureSpec(int size, int mode) {
            return (size & 0x3fffffff) | mode;
        }

        public static int getMode(int measureSpec) { return measureSpec & 0xc0000000; }
        public static int getSize(int measureSpec) { return measureSpec & 0x3fffffff; }
    }

    public interface OnClickListener {
        void onClick(View v);
    }

    public interface OnLongClickListener {
        boolean onLongClick(View v);
    }

    public interface OnTouchListener {
        boolean onTouch(View v, MotionEvent event);
    }

    public interface OnKeyListener {
        boolean onKey(View v, int keyCode, KeyEvent event);
    }

    public interface OnFocusChangeListener {
        void onFocusChange(View v, boolean hasFocus);
    }

    public interface OnHoverListener {
        boolean onHover(View v, MotionEvent event);
    }

    public interface OnGenericMotionListener {
        boolean onGenericMotion(View v, MotionEvent event);
    }

    public interface OnContextClickListener {
        boolean onContextClick(View v);
    }

    public interface OnCapturedPointerListener {
        boolean onCapturedPointer(View view, MotionEvent event);
    }

    public interface OnDragListener {
        boolean onDrag(View v, DragEvent event);
    }

    public interface OnUnhandledKeyEventListener {
        boolean onUnhandledKeyEvent(View v, KeyEvent event);
    }

    public interface CalledFromWrongThreadListener {
        void onCalledFromWrongThread();
    }

    public interface OnCreateContextMenuListener {
        void onCreateContextMenu(ContextMenu menu, View v, ContextMenu.ContextMenuInfo menuInfo);
    }

    public interface OnSystemUiVisibilityChangeListener {
        void onSystemUiVisibilityChange(int visibility);
    }

    public interface OnApplyWindowInsetsListener {
        WindowInsets onApplyWindowInsets(View v, WindowInsets insets);
    }

    public interface OnScrollChangeListener {
        void onScrollChange(View v, int scrollX, int scrollY, int oldScrollX, int oldScrollY);
    }

    public interface OnLayoutChangeListener {
        void onLayoutChange(View v, int left, int top, int right, int bottom,
                            int oldLeft, int oldTop, int oldRight, int oldBottom);
    }

    public interface OnAttachStateChangeListener {
        void onViewAttachedToWindow(View v);
        void onViewDetachedFromWindow(View v);
    }

    public static class BaseSavedState extends AbsSavedState {
        public BaseSavedState(Parcelable superState) { super(superState); }
        public BaseSavedState(Parcel source) { super(source); }
        public BaseSavedState(Parcel source, ClassLoader loader) { super(source, loader); }

        @Override
        public void writeToParcel(Parcel out, int flags) { super.writeToParcel(out, flags); }

        public static final Parcelable.ClassLoaderCreator<BaseSavedState> CREATOR =
                new Parcelable.ClassLoaderCreator<BaseSavedState>() {
                    @Override
                    public BaseSavedState createFromParcel(Parcel source, ClassLoader loader) {
                        return new BaseSavedState(source, loader);
                    }

                    @Override
                    public BaseSavedState createFromParcel(Parcel source) {
                        return new BaseSavedState(source);
                    }

                    @Override
                    public BaseSavedState[] newArray(int size) {
                        return new BaseSavedState[size];
                    }
                };
    }

    public static class DragShadowBuilder {
        private final View mView;

        public DragShadowBuilder() { this(null); }
        public DragShadowBuilder(View view) { mView = view; }
        public final View getView() { return mView; }
        public void onProvideShadowMetrics(android.graphics.Point shadowSize,
                                           android.graphics.Point shadowTouchPoint) {
            if (mView == null) return;
            int width = Math.max(1, mView.getWidth());
            int height = Math.max(1, mView.getHeight());
            if (shadowSize != null) shadowSize.set(width, height);
            if (shadowTouchPoint != null) shadowTouchPoint.set(width / 2, height / 2);
        }
        public void onDrawShadow(Canvas canvas) { if (mView != null) mView.draw(canvas); }
    }

    public static class AccessibilityDelegate {
        public void sendAccessibilityEvent(View host, int eventType) { host.sendAccessibilityEvent(eventType); }
        public void sendAccessibilityEventUnchecked(View host, AccessibilityEvent event) { host.sendAccessibilityEventUnchecked(event); }
        public boolean dispatchPopulateAccessibilityEvent(View host, AccessibilityEvent event) { return false; }
        public void onPopulateAccessibilityEvent(View host, AccessibilityEvent event) { }
        public void onInitializeAccessibilityEvent(View host, AccessibilityEvent event) { }
        public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfo info) { host.onInitializeAccessibilityNodeInfo(info); }
        public boolean onRequestSendAccessibilityEvent(ViewGroup host, View child,
                                                        AccessibilityEvent event) { return true; }
        public AccessibilityNodeProvider getAccessibilityNodeProvider(View host) { return null; }
        public boolean performAccessibilityAction(View host, int action, Bundle args) { return false; }
        public AccessibilityNodeInfo createAccessibilityNodeInfo(View host) {
            AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(host);
            host.onInitializeAccessibilityNodeInfo(info);
            return info;
        }
    }
}
