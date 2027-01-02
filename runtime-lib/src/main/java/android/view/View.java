package android.view;

import android.content.Context;
import android.util.Log;
import android.content.VmContext;
import android.content.res.ColorStateList;
import android.content.res.Resources;
import android.graphics.Canvas;
import android.graphics.Bitmap;
import android.graphics.Matrix;
import android.graphics.Outline;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.os.Binder;
import android.os.Build;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Parcel;
import android.os.Parcelable;
import android.util.AttributeSet;
import android.util.FloatProperty;
import android.util.Property;
import android.util.SparseArray;
import android.util.SparseIntArray;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.view.animation.Animation;
import android.view.autofill.AutofillValue;
import android.view.inputmethod.InputConnection;

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.Executor;

/**
 * Guest-owned Android View base class compiled by the runtime-lib module.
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

    /** AOSP View 公开的 Property<View, Float> 常量，供 ObjectAnimator 使用。 */
    public static final Property<View, Float> ALPHA =
            new FloatProperty<View>("alpha") {
                @Override public void setValue(View view, float value) { view.setAlpha(value); }
                @Override public Float get(View view) { return Float.valueOf(view.getAlpha()); }
            };
    public static final Property<View, Float> TRANSLATION_X =
            new FloatProperty<View>("translationX") {
                @Override public void setValue(View view, float value) { view.setTranslationX(value); }
                @Override public Float get(View view) { return Float.valueOf(view.getTranslationX()); }
            };
    public static final Property<View, Float> TRANSLATION_Y =
            new FloatProperty<View>("translationY") {
                @Override public void setValue(View view, float value) { view.setTranslationY(value); }
                @Override public Float get(View view) { return Float.valueOf(view.getTranslationY()); }
            };
    public static final Property<View, Float> TRANSLATION_Z =
            new FloatProperty<View>("translationZ") {
                @Override public void setValue(View view, float value) { view.setTranslationZ(value); }
                @Override public Float get(View view) { return Float.valueOf(view.getTranslationZ()); }
            };
    public static final Property<View, Float> SCALE_X =
            new FloatProperty<View>("scaleX") {
                @Override public void setValue(View view, float value) { view.setScaleX(value); }
                @Override public Float get(View view) { return Float.valueOf(view.getScaleX()); }
            };
    public static final Property<View, Float> SCALE_Y =
            new FloatProperty<View>("scaleY") {
                @Override public void setValue(View view, float value) { view.setScaleY(value); }
                @Override public Float get(View view) { return Float.valueOf(view.getScaleY()); }
            };
    public static final Property<View, Float> ROTATION =
            new FloatProperty<View>("rotation") {
                @Override public void setValue(View view, float value) { view.setRotation(value); }
                @Override public Float get(View view) { return Float.valueOf(view.getRotation()); }
            };
    public static final Property<View, Float> ROTATION_X =
            new FloatProperty<View>("rotationX") {
                @Override public void setValue(View view, float value) { view.setRotationX(value); }
                @Override public Float get(View view) { return Float.valueOf(view.getRotationX()); }
            };
    public static final Property<View, Float> ROTATION_Y =
            new FloatProperty<View>("rotationY") {
                @Override public void setValue(View view, float value) { view.setRotationY(value); }
                @Override public Float get(View view) { return Float.valueOf(view.getRotationY()); }
            };
    public static final Property<View, Float> X =
            new FloatProperty<View>("x") {
                @Override public void setValue(View view, float value) { view.setX(value); }
                @Override public Float get(View view) { return Float.valueOf(view.getX()); }
            };
    public static final Property<View, Float> Y =
            new FloatProperty<View>("y") {
                @Override public void setValue(View view, float value) { view.setY(value); }
                @Override public Float get(View view) { return Float.valueOf(view.getY()); }
            };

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
    public static final int SCROLL_CAPTURE_HINT_INCLUDE = 1;
    public static final int SCROLL_CAPTURE_HINT_EXCLUDE = 2;
    public static final int SCROLL_CAPTURE_HINT_EXCLUDE_DESCENDANTS = 4;
    public static final int LAYER_TYPE_NONE = 0;
    public static final int LAYER_TYPE_SOFTWARE = 1;
    public static final int LAYER_TYPE_HARDWARE = 2;
    public static final int NOT_FOCUSABLE = 0;
    public static final int FOCUSABLE = 1;
    public static final int FOCUSABLE_AUTO = 0x10;
    public static final int FOCUSABLES_ALL = 0;
    public static final int FOCUSABLES_TOUCH_MODE = 1;
    public static final int FOCUS_BEFORE_DESCENDANTS = 0x00020000;
    public static final int FOCUS_AFTER_DESCENDANTS = 0x00040000;
    public static final int FOCUS_BLOCK_DESCENDANTS = 0x00060000;
    public static final int MEASURED_SIZE_MASK = 0x00ffffff;
    public static final int MEASURED_STATE_MASK = 0xff000000;
    public static final int MEASURED_HEIGHT_STATE_SHIFT = 16;
    public static final int MEASURED_STATE_TOO_SMALL = 0x01000000;
    public static final int SCROLL_INDICATOR_TOP = 0x01;
    public static final int SCROLL_INDICATOR_BOTTOM = 0x02;
    public static final int SCROLL_INDICATOR_LEFT = 0x04;
    public static final int SCROLL_INDICATOR_RIGHT = 0x08;
    public static final int SCROLL_INDICATOR_START = 0x10;
    public static final int SCROLL_INDICATOR_END = 0x20;
    public static final int AUTOFILL_TYPE_NONE = 0;
    public static final int AUTOFILL_TYPE_TEXT = 1;
    public static final int AUTOFILL_TYPE_TOGGLE = 2;
    public static final int AUTOFILL_TYPE_LIST = 3;
    public static final int AUTOFILL_TYPE_DATE = 4;
    public static final int IMPORTANT_FOR_AUTOFILL_AUTO = 0x0;
    public static final int IMPORTANT_FOR_AUTOFILL_YES = 0x1;
    public static final int IMPORTANT_FOR_AUTOFILL_NO = 0x2;
    public static final int IMPORTANT_FOR_AUTOFILL_YES_EXCLUDE_DESCENDANTS = 0x4;
    public static final int IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS = 0x8;
    public static final int IMPORTANT_FOR_CONTENT_CAPTURE_AUTO = 0;
    public static final int IMPORTANT_FOR_CONTENT_CAPTURE_YES = 1;
    public static final int IMPORTANT_FOR_CONTENT_CAPTURE_NO = 2;
    public static final int IMPORTANT_FOR_CONTENT_CAPTURE_YES_EXCLUDE_DESCENDANTS = 4;
    public static final int IMPORTANT_FOR_CONTENT_CAPTURE_NO_EXCLUDE_DESCENDANTS = 8;
    public static final int ACCESSIBILITY_DATA_SENSITIVE_AUTO = 0;
    public static final int ACCESSIBILITY_DATA_SENSITIVE_YES = 1;
    public static final int ACCESSIBILITY_DATA_SENSITIVE_NO = 2;
    public static final int CONTENT_SENSITIVITY_AUTO = 0;
    public static final int CONTENT_SENSITIVITY_SENSITIVE = 1;
    public static final int CONTENT_SENSITIVITY_NOT_SENSITIVE = 2;
    public static final int FIND_VIEWS_WITH_TEXT = 0x00000001;
    public static final int FIND_VIEWS_WITH_CONTENT_DESCRIPTION = 0x00000002;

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
    /** 由平台控件构造器补建、而非应用显式设置的默认背景（宿主可还原默认外观）。 */
    public boolean mPlatformDefaultBackground;
    protected int mVisibility = VISIBLE;
    private int mDrawDepth = 0;
    protected ViewGroup.LayoutParams mLayoutParams;
    protected ViewParent mParent;
    protected Object mTag;
    protected float mAlpha = 1.0f;
    protected float mTranslationX;
    protected float mTranslationY;
    protected float mTranslationZ;
    protected float mElevation;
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
    protected int mTextAlignment = TEXT_ALIGNMENT_GRAVITY;
    protected boolean mEnabled = true;
    protected boolean mFocusable;
    protected boolean mFocusableInTouchMode;
    protected boolean mKeyboardNavigationCluster;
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
    // ---- UI 全桥接后的 VM 内 UI 状态（不再向宿主 ART 线程查询/回调）----
    private float mRotation;
    private boolean mFocused;
    private boolean mSelected;
    private boolean mActivated;
    private boolean mHasWindowFocus = true;
    private int mImportantForAccessibility;   // 默认 AUTO = 0
    private int mAccessibilityLiveRegion;     // 默认 NONE = 0
    protected boolean mAttachedToWindow;
    protected boolean mLayoutRequested;   // AOSP PFLAG_FORCE_LAYOUT
    protected boolean mLayoutRequired;    // AOSP PFLAG_LAYOUT_REQUIRED
    protected boolean mPrivateDirty;
    protected boolean mLaidOut;
    // AOSP View measure cache: keyed by the two MeasureSpec ints. Initialized
    // to impossible specs so the first measure always runs onMeasure.
    private int mOldWidthMeasureSpec = Integer.MIN_VALUE;
    private int mOldHeightMeasureSpec = Integer.MIN_VALUE;
    private int mCacheWidthSpec = Integer.MIN_VALUE;
    private int mCacheHeightSpec = Integer.MIN_VALUE;
    private int mCachedMeasureWidth;
    private int mCachedMeasureHeight;
    protected boolean mWillNotDraw;
    protected long mDrawingTime;
    protected boolean mAllowClickWhenDisabled;
    protected boolean mContextClickable;
    protected boolean mHasTransientState;
    protected boolean mScrollContainer;
    protected boolean mHorizontalFadingEdgeEnabled;
    protected boolean mVerticalFadingEdgeEnabled;
    protected boolean mTransitionVisibility;
    protected int mOverScrollMode = OVER_SCROLL_ALWAYS;
    protected int mFadingEdgeLength;
    protected int mScrollBarSize;
    protected int mScrollBarFadeDuration;
    protected int mScrollBarDefaultDelayBeforeFade;
    protected int mVerticalScrollbarPosition;
    protected int mScrollIndicators;
    protected int mScrollCaptureHint;
    protected int mLayerType = LAYER_TYPE_NONE;
    protected int mDrawingCacheBackgroundColor;
    protected int mWindowVisibility = VISIBLE;
    protected int mSourceLayoutResId;
    protected float mTransitionAlpha = 1f;
    protected int mForegroundGravity = Gravity.FILL;
    protected int mOutlineAmbientShadowColor;
    protected int mOutlineSpotShadowColor;
    protected ColorStateList mForegroundTintList;
    protected ColorStateList mBackgroundTintList;
    protected android.graphics.PorterDuff.Mode mForegroundTintMode;
    protected android.graphics.PorterDuff.Mode mBackgroundTintMode;
    protected android.graphics.BlendMode mForegroundTintBlendMode;
    protected android.graphics.BlendMode mBackgroundTintBlendMode;
    protected android.graphics.drawable.Drawable mForeground;
    protected boolean mNestedScrollingParent;
    protected boolean mPivotExplicitX;
    protected boolean mPivotExplicitY;
    protected boolean mFocusedByDefault;
    protected boolean mRevealOnFocusHint = true;
    protected boolean mForceDarkAllowed = true;
    protected boolean mDefaultFocusHighlightEnabled = true;
    protected boolean mOverlappingRendering = true;
    protected int mContentSensitivity;
    protected int mAccessibilityDataSensitive;
    protected boolean mAutoHandwritingEnabled;
    protected int mImportantForContentCapture;
    protected int mExplicitStyle;
    protected boolean mPreferKeepClear;
    protected boolean mUnbufferedDispatchRequested;
    protected boolean mDragActive;
    protected float mFrameContentVelocity;
    protected float mHandwritingOffsetLeft;
    protected float mHandwritingOffsetTop;
    protected float mHandwritingOffsetRight;
    protected float mHandwritingOffsetBottom;
    protected boolean mHandwritingDelegate;
    protected boolean mCredential;
    protected int mHandwritingDelegateFlags;

    private Drawable mBackground;
    private boolean mPaddingExplicit;
    private int mBackgroundPaddingLeft;
    private int mBackgroundPaddingTop;
    private int mBackgroundPaddingRight;
    private int mBackgroundPaddingBottom;
    private Object mAnimation;
    private ViewOverlay mOverlay;
    private ViewTreeObserver mViewTreeObserver;
    private ViewOutlineProvider mOutlineProvider;
    private android.animation.StateListAnimator mStateListAnimator;
    private PointerIcon mPointerIcon;
    private Rect mClipBounds;
    private Bitmap mDrawingCache;
    private Paint mLayerPaint;
    private java.util.Map<Integer, Integer> mAttributeSourceResourceMap = new java.util.HashMap<>();
    private SparseIntArray mAttributeResolutionStack = new SparseIntArray();
    private OnReceiveContentListener mOnReceiveContentListener;
    private String mAllowedHandwritingDelegatePackage;
    private String mAllowedHandwritingDelegatorPackage;
    private Runnable mHandwritingDelegatorCallback;
    private android.credentials.GetCredentialRequest mPendingCredentialRequest;
    private android.os.OutcomeReceiver<android.credentials.GetCredentialResponse,
            android.credentials.GetCredentialException> mPendingCredentialCallback;
    private java.util.List<Rect> mSystemGestureExclusionRects = new ArrayList<>();
    private float mRequestedFrameRate = 0f;
    private Drawable mHorizontalScrollbarThumbDrawable;
    private Drawable mHorizontalScrollbarTrackDrawable;
    private Drawable mVerticalScrollbarThumbDrawable;
    private Drawable mVerticalScrollbarTrackDrawable;
    private ScrollCaptureCallback mScrollCaptureCallback;
    private WindowInsetsAnimation.Callback mWindowInsetsAnimationCallback;
    private CalledFromWrongThreadListener mCalledFromWrongThreadListener;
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
    private OnSystemUiVisibilityChangeListener mOnSystemUiVisibilityChangeListener;
    private AccessibilityDelegate mAccessibilityDelegate;
    private TouchDelegate mTouchDelegate;
    private CharSequence mContentDescription;
    private CharSequence mAccessibilityPaneTitle;
    private CharSequence mStateDescription;
    private CharSequence mSupplementalDescription;
    private CharSequence mTooltipText;
    private String[] mAutofillHints;
    private int mImportantForAutofill = 0;
    private android.view.autofill.AutofillId mAutofillId;
    private int mLabelFor = NO_ID;
    private int mAccessibilityTraversalBefore = NO_ID;
    private int mAccessibilityTraversalAfter = NO_ID;
    private boolean mAccessibilityHeading;
    private boolean mScreenReaderFocusable;
    private boolean mAccessibilityFocused;
    private int mNextFocusUpId = NO_ID;
    private int mNextFocusDownId = NO_ID;
    private int mNextFocusLeftId = NO_ID;
    private int mNextFocusRightId = NO_ID;
    private int mNextFocusForwardId = NO_ID;
    private int mNextClusterForwardId = NO_ID;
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
        Object r = mKeyedTags == null ? null : mKeyedTags.get(key);
        return r;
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

    public ViewGroup.LayoutParams getGuestLayoutParams() {
        return mLayoutParams;
    }

    public void setLayoutParams(ViewGroup.LayoutParams params) {
        if (params == null) throw new NullPointerException("Layout parameters cannot be null");
        mLayoutParams = params;
        resolveLayoutParams();
        if (mParent instanceof ViewGroup) {
            ((ViewGroup) mParent).onSetLayoutParams(this, params);
        }
        requestLayout();
    }

    /** AOSP View.resolveLayoutParams：把 START/END 锚点按当前布局方向解析到 LP。 */
    public void resolveLayoutParams() {
        if (mLayoutParams != null) {
            mLayoutParams.resolveLayoutDirection(getLayoutDirection());
        }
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
    public int getBaseline() { return -1; }
    public long getDrawingTime() { return mDrawingTime; }
    public int getMeasuredState() { return (mMeasuredWidth & 0xff000000)
            | ((mMeasuredHeight >> 16) & 0x00ff0000); }
    public int getMeasuredWidthAndState() { return mMeasuredWidth; }
    public int getMeasuredHeightAndState() { return mMeasuredHeight; }

    public final void measure(int widthMeasureSpec, int heightMeasureSpec) {
        // AOSP View.measure 语义：
        //  - PFLAG_FORCE_LAYOUT (mLayoutRequested) 或 spec 变化才进入 measure
        //  - 两个 spec 都是 EXACTLY 且与当前 measured size 一致时无需重测
        //  - 非 forceLayout 时命中上次 measure cache 可直接复用尺寸
        //  - 真正执行过 measure 才置 PFLAG_LAYOUT_REQUIRED
        boolean hostLayoutRequested = false;
        try {
            hostLayoutRequested = VmContext.takeLayoutRequested(this);
        } catch (Throwable ignored) {
        }
        final boolean forceLayout = mLayoutRequested || hostLayoutRequested;
        final boolean specChanged =
                widthMeasureSpec != mOldWidthMeasureSpec
                || heightMeasureSpec != mOldHeightMeasureSpec;
        final boolean specExactly =
                MeasureSpec.getMode(widthMeasureSpec) == MeasureSpec.EXACTLY
                && MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.EXACTLY;
        final boolean matchesSpecSize =
                getMeasuredWidth() == MeasureSpec.getSize(widthMeasureSpec)
                && getMeasuredHeight() == MeasureSpec.getSize(heightMeasureSpec);
        final boolean needsLayout =
                specChanged && (!specExactly || !matchesSpecSize);
        if (forceLayout || needsLayout) {
            boolean cacheHit = !forceLayout
                    && widthMeasureSpec == mCacheWidthSpec
                    && heightMeasureSpec == mCacheHeightSpec;
            if (cacheHit) {
                mMeasuredWidth = mCachedMeasureWidth;
                mMeasuredHeight = mCachedMeasureHeight;
            } else {
                onMeasure(widthMeasureSpec, heightMeasureSpec);
                mCacheWidthSpec = widthMeasureSpec;
                mCacheHeightSpec = heightMeasureSpec;
                mCachedMeasureWidth = mMeasuredWidth;
                mCachedMeasureHeight = mMeasuredHeight;
            }
            // AOSP PFLAG_LAYOUT_REQUIRED: a completed measure still requires the
            // matching layout pass even when this View's own bounds do not change.
            mLayoutRequired = true;
        }
        mOldWidthMeasureSpec = widthMeasureSpec;
        mOldHeightMeasureSpec = heightMeasureSpec;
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
        // AOSP View.layout: 只有 bounds 变化或 PFLAG_LAYOUT_REQUIRED 才走
        // onLayout；measures 被 measure cache 跳过时这里也不会白跑子树布局。
        boolean changed = l != mLeft || t != mTop || r != mRight || b != mBottom;
        final int oldWidth = mRight - mLeft;
        final int oldHeight = mBottom - mTop;
        final boolean sizeChanged = (r - l) != oldWidth || (b - t) != oldHeight;
        if (changed || mLayoutRequired) {
            mLayoutRequired = false;
            mLeft = l;
            mTop = t;
            mRight = r;
            mBottom = b;
            mPrivateDirty = true;
            if (sizeChanged) {
                // AOSP View.setFrame/sizeChange：尺寸变化先回调 onSizeChanged，
                // 再使显示列表失效（自定义 View 常在此计算绘制/点击区域）。
                onSizeChanged(r - l, b - t, oldWidth, oldHeight);
                try {
                    VmContext.invalidateDisplayList(this);
                } catch (Throwable ignored) {
                }
            }
            if (mBackground != null) mBackground.setBounds(0, 0, r - l, b - t);
            onLayout(changed, l, t, r, b);
            {
                String cn = getClass().getName();
                if (cn.contains("ViewPager2$k") || cn.contains("ExpandSeekBarDragFrameLayout") || cn.contains("RoundFrameLayout") || cn.contains("CustomScrollViewPager") || cn.contains("NovelViewPager")) {
                    int cc = (this instanceof ViewGroup) ? ((ViewGroup) this).getChildCount() : -1;
                    String extra = "";
                    if (this instanceof ViewGroup) {
                        StringBuilder sb = new StringBuilder();
                        ViewGroup vg = (ViewGroup) this;
                        for (int ci = 0; ci < Math.min(cc, 12); ci++) {
                            View cv = vg.getChildAt(ci);
                            if (cv == null) continue;
                            sb.append(" ch").append(ci).append("=").append(cv.getClass().getName())
                              .append("[").append(cv.getLeft()).append(",").append(cv.getTop()).append(",")
                              .append(cv.getWidth()).append("x").append(cv.getHeight())
                              .append(" vis=").append(cv.getVisibility())
                              .append(" a=").append(cv.getAlpha()).append("]");
                        }
                        extra += sb.toString();
                    }
                    try {
                        Class<?> c = getClass();
                        while (c != null) {
                            try {
                                java.lang.reflect.Field f = c.getDeclaredField("mAdapter");
                                f.setAccessible(true);
                                Object ad = f.get(this);
                                extra = " adapter=" + (ad == null ? "null" : ad.getClass().getName());
                                if (ad != null) {
                                    try {
                                        java.lang.reflect.Method gm = ad.getClass().getMethod("getItemCount");
                                        extra += " count=" + gm.invoke(ad);
                                    } catch (Throwable gme) {
                                        extra += " gmErr=" + gme;
                                    }
                                }
                                break;
                            } catch (NoSuchFieldException nsf) {
                                c = c.getSuperclass();
                            }
                        }
                    } catch (Throwable reflE) {
                        extra = " reflErr=" + reflE;
                    }
                    android.util.Log.i("NestVmRV", "layout " + cn + "@"
                            + System.identityHashCode(this) + " " + l + "," + t + "," + r + "," + b
                            + " vis=" + getVisibility() + " a=" + getAlpha()
                            + " sx=" + getScrollX() + " sy=" + getScrollY()
                            + " tx=" + getTranslationX() + " ty=" + getTranslationY()
                            + " child=" + cc + extra);
                }
            }
            mLaidOut = true;
            if (changed) dispatchOnLayoutChange();
        }
        // AOSP View.layout 尾部才清除 PFLAG_FORCE_LAYOUT（mLayoutRequested）。
        // measure 阶段不清理：自定义容器在父布局回调里用 isLayoutRequested()
        // 判断子项是否携待布局请求（如子项 height 变化后需要重排子树）。
        mLayoutRequested = false;
    }

    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
    }

    public void setLeft(int left) {
        if (mLeft == left) return;
        int oldWidth = getWidth();
        mLeft = left;
        if (oldWidth != getWidth()) requestLayout();
        invalidate();
    }

    public void setTop(int top) {
        if (mTop == top) return;
        int oldHeight = getHeight();
        mTop = top;
        if (oldHeight != getHeight()) requestLayout();
        invalidate();
    }

    public void setRight(int right) {
        if (mRight == right) return;
        int oldWidth = getWidth();
        mRight = right;
        if (oldWidth != getWidth()) requestLayout();
        invalidate();
    }

    public void setBottom(int bottom) {
        if (mBottom == bottom) return;
        int oldHeight = getHeight();
        mBottom = bottom;
        if (oldHeight != getHeight()) requestLayout();
        invalidate();
    }

    public void setLeftTopRightBottom(int left, int top, int right, int bottom) {
        if (mLeft != left || mTop != top || mRight != right || mBottom != bottom) {
            mLeft = left;
            mTop = top;
            mRight = right;
            mBottom = bottom;
            requestLayout();
            invalidate();
        }
    }

    public void offsetLeftAndRight(int offset) {
        if (offset != 0) {
            mLeft += offset;
            mRight += offset;
            // AOSP View.offsetLeftAndRight：位置变化只需重新合成，不重录显示列表。
            try {
                VmContext.invalidateViewProperty(this);
            } catch (Throwable ignored) {
            }
        }
    }

    public void offsetTopAndBottom(int offset) {
        if (offset != 0) {
            mTop += offset;
            mBottom += offset;
            // AOSP View.offsetTopAndBottom：同上，轨迹只改 RenderNode 位置。
            try {
                VmContext.invalidateViewProperty(this);
            } catch (Throwable ignored) {
            }
        }
    }

    public void draw(Canvas canvas) {
        if (mVisibility != VISIBLE) return;
        int saveCount = canvas.save();
        int viewW = mRight - mLeft;
        int viewH = mBottom - mTop;
        boolean hasViewport = viewW > 0 && viewH > 0;
        if (hasViewport) nativePushViewport(canvas, viewW, viewH);
        mDrawDepth++;
        try {
            if (mScrollX != 0 || mScrollY != 0) canvas.translate(-mScrollX, -mScrollY);
            drawBackground(canvas);
            boolean captureDraw = beginViewDraw(canvas);
            boolean drawOk = false;
            try {
                onDraw(canvas);
                drawOk = true;
            } finally {
                endViewDraw(canvas, captureDraw, drawOk);
            }
            boolean captureOverlay = beginViewOverlayDraw(canvas);
            boolean overlayOk = false;
            try {
                dispatchDraw(canvas);
                overlayOk = true;
            } finally {
                endViewOverlayDraw(canvas, captureOverlay, overlayOk);
            }
            onDrawForeground(canvas);
            if (mOverlay != null) mOverlay.draw(canvas);
        } finally {
            mDrawDepth--;
            if (hasViewport) nativePopViewport(canvas);
            canvas.restoreToCount(saveCount);
        }
    }

    /**
     * VM-owned custom-draw capture seam. The implementation checks whether
     * this view owns an app-level onDraw before recording canvas commands; the
     * Java path keeps background/dispatch/foreground semantics intact.
     */
    private native void nativeSetBackgroundResource(int resid);
    private native boolean beginViewDraw(Canvas canvas);
    private native void endViewDraw(Canvas canvas, boolean capture, boolean ok);
    private native boolean beginViewOverlayDraw(Canvas canvas);
    private native void endViewOverlayDraw(Canvas canvas, boolean capture, boolean ok);
    private native boolean beginViewForegroundDraw(Canvas canvas);
    private native void endViewForegroundDraw(Canvas canvas, boolean capture, boolean ok);
    private native void nativePushViewport(Canvas canvas, int width, int height);
    private native void nativePopViewport(Canvas canvas);

    protected void onDrawScrollBars(Canvas canvas) { }
    public void buildLayer() {
        if (mLayerType == LAYER_TYPE_NONE) mLayerType = LAYER_TYPE_HARDWARE;
        invalidate();
    }
    public boolean checkInputConnectionProxy(View view) { return false; }
    public boolean isShowingLayoutBounds() { return false; }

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

    public void onDrawForeground(Canvas canvas) {
        if (mForeground == null) return;
        int width = getWidth();
        int height = getHeight();
        int fw = mForeground.getIntrinsicWidth();
        int fh = mForeground.getIntrinsicHeight();
        if (fw < 0) fw = width;
        if (fh < 0) fh = height;
        int left = 0;
        int top = 0;
        int horizontal = mForegroundGravity & Gravity.HORIZONTAL_GRAVITY_MASK;
        int vertical = mForegroundGravity & Gravity.VERTICAL_GRAVITY_MASK;
        if (horizontal == Gravity.CENTER_HORIZONTAL) left = (width - fw) / 2;
        else if (horizontal == Gravity.RIGHT) left = width - fw;
        if (vertical == Gravity.CENTER_VERTICAL) top = (height - fh) / 2;
        else if (vertical == Gravity.BOTTOM) top = height - fh;
        mForeground.setBounds(left, top, left + fw, top + fh);
        boolean capture = beginViewForegroundDraw(canvas);
        boolean ok = false;
        try {
            mForeground.draw(canvas);
            ok = true;
        } finally {
            endViewForegroundDraw(canvas, capture, ok);
        }
    }

    public void invalidate() {
        // 只置脏：宿主按场景帧重绘，不再把 invalidate 送回 ART 线程。
        mPrivateDirty = true;
        // The VM session loop owns frame pacing. Notify the native dirty seam
        // so an invalidation-only change (property animation, custom onDraw
        // phase, drawable) is reflected in the next Guest UI frame.
        try {
            VmContext.invalidate(this);
        } catch (Throwable ignored) {
        }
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

    public void postInvalidateOnAnimation() {
        postOnAnimation(new Runnable() {
            @Override public void run() { invalidate(); }
        });
    }

    public void postInvalidateOnAnimation(int left, int top, int right, int bottom) {
        postOnAnimation(new Runnable() {
            @Override public void run() { invalidate(left, top, right, bottom); }
        });
    }

    public void requestLayout() {
        // AOSP View.requestLayout：置位自身 FORCE_LAYOUT，按 ViewParent 虚调用向
        // 上传播（父容器可覆写拦截，如 RecyclerView 布局期 startIntercept-
        // RequestLayout 把子项绑定期的重排合并到本次 dispatchLayout）。不能直接
        // 遍历所有祖先强制置脏，否则布局期子项 setText/setBackground 会穿透
        // 拦截器，每帧反复请求整树 layout（RecyclerView 无限重绑）。
        mLayoutRequested = true;
        ViewParent parent = mParent;
        if (parent == null) {
            try {
                VmContext.requestLayout(this);
            } catch (Throwable ignored) {
            }
            return;
        }
        if (!parent.isLayoutRequested()) {
            parent.requestLayout();
            if (!parent.isLayoutRequested()) {
                // 父容器覆写 requestLayout 但拦截了传播（未置位自身标记）：
                // 仍需通知宿主调度 traversal，保证延迟的布局/绘制不被饿死。
                try {
                    VmContext.requestLayout(this);
                } catch (Throwable ignored) {
                }
            }
        } else {
            // 祖先已残留 FORCE_LAYOUT 时，按 AOSP 语义本应已存在一次待执行
            // traversal；但宿主的 layout 请求可能在叠加窗口/前一次遍历中被
            // 消费而丢失，之后所有 requestLayout 都会被这个陈旧标记拦住，
            // 导致可见性切换（GONE→VISIBLE）等永远不再 measure/layout。
            // 这里仍通知宿主并沿祖先链登记本视图（宿主侧脏集合会被
            // View.measure 通过 takeLayoutRequested 消费并强制进入 onMeasure），
            // 避免布局更新被永久吞掉。
            try {
                VmContext.requestLayout(this);
            } catch (Throwable ignored) {
            }
        }
    }

    public boolean isLayoutRequested() {
        return mLayoutRequested;
    }

    public void forceLayout() {
        mLayoutRequested = true;
    }

    public boolean isInLayout() { return false; }
    public boolean isDirty() { return mPrivateDirty || mLayoutRequested; }

    public void saveHierarchyState(SparseArray<Parcelable> container) {
        if (container == null || mId == NO_ID) return;
        Parcelable state = onSaveInstanceState();
        if (state != null) container.put(mId, state);
    }

    public void restoreHierarchyState(SparseArray<Parcelable> container) {
        if (container == null || mId == NO_ID) return;
        Parcelable state = container.get(mId);
        if (state != null) onRestoreInstanceState(state);
    }

    protected void dispatchSaveInstanceState(SparseArray<Parcelable> container) {
        saveHierarchyState(container);
    }

    protected void dispatchRestoreInstanceState(SparseArray<Parcelable> container) {
        restoreHierarchyState(container);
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
    public int getTextAlignment() { return mTextAlignment; }
    public void setTextAlignment(int textAlignment) {
        mTextAlignment = textAlignment;
        requestLayout();
        invalidate();
    }

    public void setLayoutDirection(int layoutDirection) {
        if (layoutDirection < LAYOUT_DIRECTION_LTR || layoutDirection > LAYOUT_DIRECTION_LOCALE) {
            throw new IllegalArgumentException("Invalid layout direction " + layoutDirection);
        }
        if (mLayoutDirection != layoutDirection) {
            mLayoutDirection = layoutDirection;
            onRtlPropertiesChanged(layoutDirection);
            resolveLayoutParams();
            requestLayout();
            invalidate();
        }
    }

    public void setTextDirection(int textDirection) {
        mTextDirection = textDirection;
        requestLayout();
        invalidate();
    }

    public void onRtlPropertiesChanged(int layoutDirection) { }

    public void dispatchScreenStateChanged(int screenState) {
        onScreenStateChanged(screenState);
    }

    public void onScreenStateChanged(int screenState) { }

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
        // AOSP setFlags：可见性变化需向下派发 aggregated visibility，
        // ImageView 据此把内容 Drawable setVisible，异步图片组件才会挂载
        // 回调并真正发起图片请求。
        boolean shown = true;
        View cur = this;
        int depth = 0;
        while (cur != null && depth++ < 64) {
            if (cur.mVisibility != VISIBLE) { shown = false; break; }
            cur = cur.mParent instanceof View ? (View) cur.mParent : null;
        }
        dispatchVisibilityAggregated(shown);
        invalidate();
        requestLayout();
    }

    private boolean mInVisibilityDispatch = false;

    public boolean dispatchVisibilityAggregated(boolean isVisible) {
        boolean visible = isVisible && mVisibility == VISIBLE;
        if (mInVisibilityDispatch) return visible;
        mInVisibilityDispatch = true;
        try {
            onVisibilityAggregated(visible);
            dispatchVisibilityAggregatedChildren(visible);
        } finally {
            mInVisibilityDispatch = false;
        }
        return visible;
    }

    protected void dispatchVisibilityAggregatedChildren(boolean visible) { }

    protected void onVisibilityChanged(View changedView, int visibility) {
    }

    protected void dispatchVisibilityChanged(View changedView, int visibility) {
        onVisibilityChanged(changedView, visibility);
    }

    public void dispatchWindowVisibilityChanged(int visibility) {
        mWindowVisibility = visibility;
        onWindowVisibilityChanged(visibility);
    }

    public int getWindowVisibility() {
        return mWindowVisibility;
    }

    public void dispatchDisplayHint(int hint) {
        onDisplayHint(hint);
    }

    protected void onDisplayHint(int hint) {
    }

    public void dispatchConfigurationChanged(android.content.res.Configuration config) {
        onConfigurationChanged(config);
    }

    protected void onConfigurationChanged(android.content.res.Configuration config) {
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
    public void setTransitionAlpha(float alpha) {
        mTransitionAlpha = Math.max(0f, Math.min(1f, alpha));
        invalidate();
    }
    public float getTransitionAlpha() { return mTransitionAlpha; }
    public void setTransitionVisibility(int visibility) { setVisibility(visibility); }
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
    public void setRotation(float value) { if (mRotation != value) { mRotation = value; invalidate(); } }
    public float getRotation() { return mRotation; }
    public void setRotationX(float value) { mRotationX = value; invalidate(); }
    public void setRotationY(float value) { mRotationY = value; invalidate(); }
    public float getRotationX() { return mRotationX; }
    public float getRotationY() { return mRotationY; }
    public void setPivotX(float value) { mPivotX = value; mPivotExplicitX = true; invalidate(); }
    public void setPivotY(float value) { mPivotY = value; mPivotExplicitY = true; invalidate(); }
    public float getPivotX() { return mPivotX; }
    public float getPivotY() { return mPivotY; }
    public boolean isPivotSet() { return mPivotExplicitX || mPivotExplicitY; }
    public void resetPivot() {
        mPivotExplicitX = false;
        mPivotExplicitY = false;
        invalidate();
    }
    public void setCameraDistance(float distance) { mCameraDistance = distance; invalidate(); }
    public float getCameraDistance() { return mCameraDistance; }
    public void setElevation(float elevation) { if (mElevation != elevation) { mElevation = elevation; invalidate(); } }
    public float getElevation() { return mElevation; }
    public float getZ() { return mElevation + mTranslationZ; }
    public void setZ(float z) { setTranslationZ(z - mElevation); }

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

    public Matrix getMatrix() {
        Matrix matrix = new Matrix();
        getMatrix(matrix);
        return matrix;
    }

    public Matrix getAnimationMatrix() { return null; }
    public void setAnimationMatrix(Matrix matrix) { invalidate(); }

    public void transformMatrixToGlobal(Matrix matrix) {
        if (matrix == null) return;
        matrix.preTranslate(mLeft - mScrollX, mTop - mScrollY);
    }

    public void transformMatrixToLocal(Matrix matrix) {
        if (matrix == null) return;
        matrix.postTranslate(mScrollX - mLeft, mScrollY - mTop);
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
        if (x < 0 && getClass().getName().contains("ViewPager")) {
            String vpInfo = "";
            try {
                Object ci = getClass().getMethod("getCurrentItem").invoke(this);
                Object ad = getClass().getMethod("getAdapter").invoke(this);
                int cnt = -1;
                if (ad != null) {
                    try { cnt = (Integer) ad.getClass().getMethod("getCount").invoke(ad); }
                    catch (Throwable t) { cnt = -2; }
                }
                Class<?> k = getClass();
                String fields = "";
                while (k != null) {
                    try {
                        java.lang.reflect.Field f1 = k.getDeclaredField("mFirstOffset");
                        java.lang.reflect.Field f2 = k.getDeclaredField("mLastOffset");
                        java.lang.reflect.Field f3 = k.getDeclaredField("mCurItem");
                        f1.setAccessible(true); f2.setAccessible(true); f3.setAccessible(true);
                        fields = " first=" + f1.get(this) + " last=" + f2.get(this)
                                + " mCurItem=" + f3.get(this);
                        break;
                    } catch (NoSuchFieldException e) { k = k.getSuperclass(); }
                }
                vpInfo = " ci=" + ci + " cnt=" + cnt + " w=" + getWidth() + fields;
            } catch (Throwable t) {
                vpInfo = " vpErr=" + t;
            }
            android.util.Log.i("NestVmRV", "neg scrollTo " + getClass().getName()
                    + " x=" + x + " y=" + y + " cur=" + mScrollX + ","
                    + mScrollY + vpInfo + "\n" + android.util.Log.getStackTraceString(new Throwable()));
        }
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

    protected boolean awakenScrollBars() { return awakenScrollBars(0, true); }
    protected boolean awakenScrollBars(int startDelay) { return awakenScrollBars(startDelay, true); }
    protected boolean awakenScrollBars(int startDelay, boolean invalidate) {
        if (invalidate) invalidate();
        return isScrollContainer();
    }

    protected int computeHorizontalScrollExtent() { return getWidth(); }
    protected int computeHorizontalScrollOffset() { return mScrollX; }
    protected int computeHorizontalScrollRange() { return getWidth(); }
    protected int computeVerticalScrollExtent() { return getHeight(); }
    protected int computeVerticalScrollOffset() { return mScrollY; }
    protected int computeVerticalScrollRange() { return getHeight(); }
    public void computeScroll() { }

    public boolean isScrollContainer() { return mScrollContainer; }
    public void setScrollContainer(boolean isScrollContainer) { mScrollContainer = isScrollContainer; }
    public int getOverScrollMode() { return mOverScrollMode; }
    public void setOverScrollMode(int overScrollMode) {
        if (overScrollMode != OVER_SCROLL_ALWAYS
                && overScrollMode != OVER_SCROLL_IF_CONTENT_SCROLLS
                && overScrollMode != OVER_SCROLL_NEVER) {
            throw new IllegalArgumentException("Invalid overscroll mode");
        }
        mOverScrollMode = overScrollMode;
        invalidate();
    }
    public void setFadingEdgeLength(int length) { mFadingEdgeLength = Math.max(0, length); }
    public int getHorizontalFadingEdgeLength() { return mFadingEdgeLength; }
    public int getVerticalFadingEdgeLength() { return mFadingEdgeLength; }
    public void setHorizontalFadingEdgeEnabled(boolean enabled) { mHorizontalFadingEdgeEnabled = enabled; }
    public boolean isHorizontalFadingEdgeEnabled() { return mHorizontalFadingEdgeEnabled; }
    public void setVerticalFadingEdgeEnabled(boolean enabled) { mVerticalFadingEdgeEnabled = enabled; }
    public boolean isVerticalFadingEdgeEnabled() { return mVerticalFadingEdgeEnabled; }
    protected float getLeftFadingEdgeStrength() { return 0f; }
    protected float getRightFadingEdgeStrength() { return 0f; }
    protected float getTopFadingEdgeStrength() { return 0f; }
    protected float getBottomFadingEdgeStrength() { return 0f; }
    protected int getLeftPaddingOffset() { return 0; }
    protected int getRightPaddingOffset() { return 0; }
    protected int getTopPaddingOffset() { return 0; }
    protected int getBottomPaddingOffset() { return 0; }
    protected boolean isPaddingOffsetRequired() { return false; }
    public int getScrollBarSize() { return mScrollBarSize; }
    public void setScrollBarSize(int size) { mScrollBarSize = Math.max(0, size); }
    public int getScrollBarFadeDuration() { return mScrollBarFadeDuration; }
    public void setScrollBarFadeDuration(int duration) { mScrollBarFadeDuration = Math.max(0, duration); }
    public int getScrollBarDefaultDelayBeforeFade() { return mScrollBarDefaultDelayBeforeFade; }
    public void setScrollBarDefaultDelayBeforeFade(int delay) { mScrollBarDefaultDelayBeforeFade = Math.max(0, delay); }
    public int getVerticalScrollbarPosition() { return mVerticalScrollbarPosition; }
    public void setVerticalScrollbarPosition(int position) { mVerticalScrollbarPosition = position; }
    public int getScrollIndicators() { return mScrollIndicators; }
    public void setScrollIndicators(int indicators) { mScrollIndicators = indicators; }
    public int getScrollCaptureHint() { return mScrollCaptureHint; }
    public void setScrollCaptureHint(int hint) { mScrollCaptureHint = hint; }
    public void setHorizontalScrollbarThumbDrawable(Drawable drawable) {
        mHorizontalScrollbarThumbDrawable = drawable;
    }
    public Drawable getHorizontalScrollbarThumbDrawable() {
        return mHorizontalScrollbarThumbDrawable;
    }
    public void setHorizontalScrollbarTrackDrawable(Drawable drawable) {
        mHorizontalScrollbarTrackDrawable = drawable;
    }
    public Drawable getHorizontalScrollbarTrackDrawable() {
        return mHorizontalScrollbarTrackDrawable;
    }
    public void setVerticalScrollbarThumbDrawable(Drawable drawable) {
        mVerticalScrollbarThumbDrawable = drawable;
    }
    public Drawable getVerticalScrollbarThumbDrawable() {
        return mVerticalScrollbarThumbDrawable;
    }
    public void setVerticalScrollbarTrackDrawable(Drawable drawable) {
        mVerticalScrollbarTrackDrawable = drawable;
    }
    public Drawable getVerticalScrollbarTrackDrawable() {
        return mVerticalScrollbarTrackDrawable;
    }
    public int getHorizontalScrollbarHeight() { return mScrollBarSize; }
    public int getVerticalScrollbarWidth() { return mScrollBarSize; }
    public void setScrollCaptureCallback(ScrollCaptureCallback callback) {
        mScrollCaptureCallback = callback;
    }
    public void onScrollCaptureSearch(Rect localVisibleRect, android.graphics.Point windowOffset,
                                      java.util.function.Consumer<ScrollCaptureTarget> targets) {
        if (mScrollCaptureCallback != null && localVisibleRect != null && targets != null) {
            Rect bounds = new Rect();
            if (getGlobalVisibleRect(bounds)) {
                targets.accept(new ScrollCaptureTarget(this, localVisibleRect,
                        windowOffset, mScrollCaptureCallback));
            }
        }
    }
    public int getLayerType() { return mLayerType; }
    public void setLayerType(int layerType, Paint paint) {
        if (layerType < LAYER_TYPE_NONE || layerType > LAYER_TYPE_HARDWARE) {
            throw new IllegalArgumentException("Invalid layer type");
        }
        mLayerType = layerType;
        invalidate();
    }

    public void setOnClickListener(OnClickListener listener) {
        if (!mClickable) mClickable = true;
        mOnClickListener = listener;
    }

    public boolean hasOnClickListeners() {
        return mOnClickListener != null;
    }

    public boolean hasOnLongClickListeners() {
        return mOnLongClickListener != null;
    }

    public void setOnLongClickListener(OnLongClickListener listener) {
        if (!mLongClickable) mLongClickable = true;
        mOnLongClickListener = listener;
    }

    public boolean performClick() {
        if (!mEnabled && !mAllowClickWhenDisabled) return false;
        sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_CLICKED);
        if (mOnClickListener != null) mOnClickListener.onClick(this);
        return true;
    }

    public boolean callOnClick() {
        if (mOnClickListener == null) return false;
        mOnClickListener.onClick(this);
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

    public boolean performContextClick() {
        if (!mContextClickable || mOnContextClickListener == null) return false;
        sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_CONTEXT_CLICKED);
        return mOnContextClickListener.onContextClick(this);
    }

    public void setContextClickable(boolean contextClickable) {
        mContextClickable = contextClickable;
    }

    public boolean isContextClickable() {
        return mContextClickable;
    }

    public void setAllowClickWhenDisabled(boolean clickableWhenDisabled) {
        mAllowClickWhenDisabled = clickableWhenDisabled;
    }

    public void cancelLongPress() {
        setPressed(false);
    }

    public void cancelPendingInputEvents() {
        onCancelPendingInputEvents();
    }

    public void onCancelPendingInputEvents() {
        cancelLongPress();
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
    public boolean dispatchDragEvent(DragEvent event) {
        if (event != null) {
            if (event.getAction() == DragEvent.ACTION_DRAG_STARTED) mDragActive = true;
            else if (event.getAction() == DragEvent.ACTION_DRAG_ENDED) mDragActive = false;
        }
        if (mOnDragListener != null && mOnDragListener.onDrag(this, event)) return true;
        return onDragEvent(event);
    }
    public boolean onDragEvent(DragEvent event) { return false; }
    public void cancelDragAndDrop() {
        mDragActive = false;
    }
    public void setOnCreateContextMenuListener(OnCreateContextMenuListener listener) { mOnCreateContextMenuListener = listener; }
    public OnCreateContextMenuListener getOnCreateContextMenuListener() { return mOnCreateContextMenuListener; }
    public void setOnScrollChangeListener(OnScrollChangeListener listener) { mOnScrollChangeListener = listener; }
    public OnScrollChangeListener getOnScrollChangeListener() { return mOnScrollChangeListener; }
    public void setOnReceiveContentListener(String[] mimeTypes, OnReceiveContentListener listener) {
        mOnReceiveContentListener = listener;
    }
    public String[] getReceiveContentMimeTypes() { return null; }
    public ContentInfo performReceiveContent(ContentInfo payload) {
        return mOnReceiveContentListener == null
                ? payload : mOnReceiveContentListener.onReceiveContent(this, payload);
    }
    public void setOnSystemUiVisibilityChangeListener(OnSystemUiVisibilityChangeListener listener) {
        mOnSystemUiVisibilityChangeListener = listener;
    }

    public boolean dispatchTouchEvent(MotionEvent event) {
        mUnbufferedDispatchRequested = false;
        // AOSP View.dispatchTouchEvent：OnTouchListener 优先，否则交给 onTouchEvent。
        boolean result = false;
        if (mOnTouchListener != null && mEnabled && mOnTouchListener.onTouch(this, event)) {
            result = true;
        }
        if (!result && onTouchEvent(event)) {
            result = true;
        }
        return result;
    }

    /** AOSP View.mPrivateFlags PFLAG_CANCEL_NEXT_UP_EVENT（ViewGroup 取消子目标时使用）。 */
    boolean mCancelNextUpEvent;

    /** AOSP View.mTouchSlop 懒初始化（ViewConfiguration.getScaledTouchSlop）。 */
    private int mTouchSlop = -1;

    private int touchSlop() {
        if (mTouchSlop < 0) {
            ViewConfiguration vc = ViewConfiguration.get(getContext());
            mTouchSlop = vc != null ? vc.getScaledTouchSlop() : 8;
            if (mTouchSlop <= 0) mTouchSlop = 8;
        }
        return mTouchSlop;
    }

    /** AOSP View.pointInView：本地坐标是否落在本视图边界（含 slop 容差）内。 */
    public boolean pointInView(float localX, float localY) {
        return pointInView(localX, localY, 0f);
    }

    private boolean pointInView(float localX, float localY, float slop) {
        return localX >= -slop && localY >= -slop
                && localX < ((mRight - mLeft) + slop)
                && localY < ((mBottom - mTop) + slop);
    }

    public boolean onTouchEvent(MotionEvent event) {
        // AOSP View.onTouchEvent 简版：pressed 状态机 + touch slop + UP 在界内才点击。
        final boolean clickable = isClickable();
        final boolean longClickable = isLongClickable();
        final boolean contextClickable = isContextClickable();
        if (!clickable && !longClickable && !contextClickable) {
            return false;
        }
        final int action = event.getActionMasked();
        if (!mEnabled) {
            // AOSP：禁用视图吞掉事件但不产生点击。
            return clickable || longClickable || contextClickable;
        }
        switch (action) {
            case MotionEvent.ACTION_DOWN: {
                mHasPerformedLongPress = false;
                mCancelNextUpEvent = false;
                setPressed(true);
                break;
            }
            case MotionEvent.ACTION_MOVE: {
                if (mPressed) {
                    final float x = event.getX();
                    final float y = event.getY();
                    if (!pointInView(x, y, touchSlop())) {
                        // 移出视图（含 touch slop）→ 取消按下态（AOSP removeLongPressCallback + setPressed(false)）
                        setPressed(false);
                    }
                }
                break;
            }
            case MotionEvent.ACTION_UP: {
                final boolean wasPressed = mPressed;
                boolean clickHandled = false;
                if (wasPressed && !mHasPerformedLongPress && !mCancelNextUpEvent) {
                    if (clickable) {
                        clickHandled = performClick();
                    }
                }
                mCancelNextUpEvent = false;
                setPressed(false);
                // 无论 click 是否消费，AOSP 对可点击视图的 UP 都返回 true（消费序列）
                return clickHandled || clickable || longClickable || contextClickable;
            }
            case MotionEvent.ACTION_CANCEL: {
                setPressed(false);
                mCancelNextUpEvent = false;
                break;
            }
            default:
                break;
        }
        return true;
    }

    boolean mHasPerformedLongPress;

    public boolean dispatchKeyEvent(KeyEvent event) {
        if (mOnKeyListener != null && mOnKeyListener.onKey(this, event.getKeyCode(), event)) {
            return true;
        }
        if (event.getAction() == KeyEvent.ACTION_UP
                && (event.getKeyCode() == KeyEvent.KEYCODE_DPAD_CENTER
                        || event.getKeyCode() == KeyEvent.KEYCODE_ENTER)
                && isEnabled() && isClickable()) {
            performClick();
            return true;
        }
        if (event.dispatch(this)) return true;
        for (OnUnhandledKeyEventListener listener
                : new ArrayList<>(mUnhandledKeyListeners)) {
            if (listener.onUnhandledKeyEvent(this, event)) return true;
        }
        return false;
    }

    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (mOnGenericMotionListener != null
                && mOnGenericMotionListener.onGenericMotion(this, event)) {
            return true;
        }
        return onGenericMotionEvent(event);
    }

    public boolean startNestedScroll(int axes) {
        if (mParent == null) return false;
        boolean accepted = mParent.onStartNestedScroll(this, this, axes);
        if (accepted) mNestedScrollingParent = true;
        return accepted;
    }

    public void stopNestedScroll() {
        if (mNestedScrollingParent && mParent != null) {
            mParent.onStopNestedScroll(this);
        }
        mNestedScrollingParent = false;
    }

    public boolean hasNestedScrollingParent() { return mNestedScrollingParent; }

    public boolean dispatchNestedScroll(int dxConsumed, int dyConsumed,
                                        int dxUnconsumed, int dyUnconsumed,
                                        int[] offsetInWindow) {
        if (!mNestedScrollingParent || mParent == null) return false;
        mParent.onNestedScroll(this, dxConsumed, dyConsumed, dxUnconsumed, dyUnconsumed);
        return true;
    }

    public boolean dispatchNestedPreScroll(int dx, int dy, int[] consumed,
                                           int[] offsetInWindow) {
        if (!mNestedScrollingParent || mParent == null) return false;
        mParent.onNestedPreScroll(this, dx, dy, consumed);
        return consumed != null && (consumed[0] != 0 || consumed[1] != 0);
    }

    public boolean dispatchNestedFling(float velocityX, float velocityY, boolean consumed) {
        return mNestedScrollingParent && mParent != null
                && mParent.onNestedFling(this, velocityX, velocityY, consumed);
    }

    public boolean dispatchNestedPreFling(float velocityX, float velocityY) {
        return mNestedScrollingParent && mParent != null
                && mParent.onNestedPreFling(this, velocityX, velocityY);
    }

    public boolean dispatchNestedPrePerformAccessibilityAction(int action, Bundle arguments) {
        return mNestedScrollingParent && mParent != null
                && mParent.onNestedPrePerformAccessibilityAction(this, action, arguments);
    }

    public boolean onGenericMotionEvent(MotionEvent event) { return false; }

    protected boolean dispatchHoverEvent(MotionEvent event) {
        if (mOnHoverListener != null && mOnHoverListener.onHover(this, event)) return true;
        return onHoverEvent(event);
    }

    protected boolean onHoverEvent(MotionEvent event) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_HOVER_ENTER) setHovered(true);
        else if (action == MotionEvent.ACTION_HOVER_EXIT) setHovered(false);
        return false;
    }

    protected void onHoverChanged(boolean hovered) {
        refreshDrawableState();
    }

    protected boolean dispatchGenericPointerEvent(MotionEvent event) {
        return false;
    }

    protected boolean dispatchGenericFocusedEvent(MotionEvent event) {
        return false;
    }

    public boolean dispatchTrackballEvent(MotionEvent event) {
        return onTrackballEvent(event);
    }

    public boolean onTrackballEvent(MotionEvent event) { return false; }

    public boolean dispatchCapturedPointerEvent(MotionEvent event) {
        return mOnCapturedPointerListener != null
                && mOnCapturedPointerListener.onCapturedPointer(this, event);
    }

    public boolean onCapturedPointerEvent(MotionEvent event) { return false; }

    public void dispatchPointerCaptureChanged(boolean hasCapture) {
        onPointerCaptureChange(hasCapture);
    }

    public void onPointerCaptureChange(boolean hasCapture) {
    }

    public boolean dispatchKeyShortcutEvent(KeyEvent event) { return onKeyShortcut(event.getKeyCode(), event); }
    public boolean onKeyShortcut(int keyCode, KeyEvent event) { return false; }
    public boolean dispatchKeyEventPreIme(KeyEvent event) { return onKeyPreIme(event.getKeyCode(), event); }
    public boolean onKeyPreIme(int keyCode, KeyEvent event) { return false; }

    protected boolean onFilterTouchEventForSecurity(MotionEvent event) {
        return (event.getFlags() & MotionEvent.FLAG_WINDOW_IS_OBSCURED) == 0
                || !getFilterTouchesWhenObscured();
    }

    public boolean onKeyDown(int keyCode, KeyEvent event) { return false; }
    public boolean onKeyLongPress(int keyCode, KeyEvent event) { return false; }
    public boolean onKeyUp(int keyCode, KeyEvent event) { return false; }
    public boolean onKeyMultiple(int keyCode, int repeatCount, KeyEvent event) { return false; }
    public boolean onCheckIsTextEditor() { return false; }
    public InputConnection onCreateInputConnection(android.view.inputmethod.EditorInfo outAttrs) {
        return null;
    }

    public void addOnUnhandledKeyEventListener(OnUnhandledKeyEventListener listener) {
        if (listener != null && !mUnhandledKeyListeners.contains(listener)) {
            mUnhandledKeyListeners.add(listener);
        }
    }

    public void removeOnUnhandledKeyEventListener(OnUnhandledKeyEventListener listener) {
        mUnhandledKeyListeners.remove(listener);
    }

    public void registerCalledFromWrongThreadListener(CalledFromWrongThreadListener listener) {
        mCalledFromWrongThreadListener = listener;
    }

    public void unregisterCalledFromWrongThreadListener(CalledFromWrongThreadListener listener) {
        if (mCalledFromWrongThreadListener == listener) mCalledFromWrongThreadListener = null;
    }

    private boolean mTouchscreenBlocksFocus;

    /** AOSP View.setTouchscreenBlocksFocus：触摸模式下是否拦截焦点进入子视图。 */
    public void setTouchscreenBlocksFocus(boolean touchscreenBlocksFocus) {
        mTouchscreenBlocksFocus = touchscreenBlocksFocus;
    }

    public boolean getTouchscreenBlocksFocus() {
        return mTouchscreenBlocksFocus;
    }

    public void setFocusable(boolean focusable) { mFocusable = focusable; }
    public void setFocusable(int focusable) { mFocusable = focusable != 0; }
    public boolean isFocusable() { return mFocusable; }
    public int getFocusable() { return mFocusable ? FOCUSABLE : FOCUSABLE_AUTO; }
    public void setFocusableInTouchMode(boolean focusable) { mFocusableInTouchMode = focusable; }
    public boolean isFocusableInTouchMode() { return mFocusableInTouchMode; }
    public boolean isFocused() { return mFocused || mFocusedByDefault; }
    public boolean hasFocus() { return isFocused(); }
    public boolean hasFocusable() {
        return mVisibility == VISIBLE && mEnabled && mFocusable;
    }
    public boolean hasExplicitFocusable() { return hasFocusable(); }
    public final boolean requestFocus() { return requestFocus(FOCUS_DOWN); }
    public final boolean requestFocus(int direction) { return requestFocus(direction, null); }
    public boolean requestFocus(int direction, Rect previouslyFocusedRect) {
        // 焦点完全由 VM 维护：不再向宿主请求。
        if (!mEnabled || !mFocusable) return false;
        View root = getRootView();
        if (root != null) {
            View previous = root.findFocus();
            if (previous != null && previous != this) {
                previous.clearFocus();
            }
        }
        if (!mFocused) {
            mFocused = true;
            onFocusChanged(true, direction, previouslyFocusedRect);
            refreshDrawableState();
        }
        return true;
    }

    public void clearFocus() {
        if (mFocused) {
            mFocused = false;
            onFocusChanged(false, FOCUS_DOWN, null);
            refreshDrawableState();
        }
    }

    public boolean requestFocusFromTouch() {
        return requestFocus(FOCUS_DOWN);
    }

    public boolean restoreDefaultFocus() {
        return requestFocus(FOCUS_DOWN);
    }

    public View findFocus() {
        return isFocused() ? this : null;
    }

    public View focusSearch(int direction) {
        if (mParent != null) {
            View found = mParent.focusSearch(this, direction);
            if (found != null) return found;
        }
        View root = getRootView();
        if (root instanceof ViewGroup) {
            return ((ViewGroup) root).focusSearch(this, direction);
        }
        return null;
    }

    public void addFocusables(ArrayList<View> views, int direction) {
        addFocusables(views, direction, FOCUSABLES_ALL);
    }

    public void addFocusables(ArrayList<View> views, int direction, int focusableMode) {
        if (views == null || mVisibility != VISIBLE || !mEnabled || !isFocusable()) return;
        if (mFocusableInTouchMode != (focusableMode == FOCUSABLES_TOUCH_MODE)
                && focusableMode == FOCUSABLES_TOUCH_MODE) {
            return;
        }
        if (!views.contains(this)) views.add(this);
    }

    public ArrayList<View> getFocusables(int direction) {
        ArrayList<View> result = new ArrayList<>();
        addFocusables(result, direction);
        return result;
    }

    public void addTouchables(ArrayList<View> views) {
        if (views != null && mVisibility == VISIBLE && mEnabled
                && (isClickable() || isLongClickable() || isContextClickable())) {
            views.add(this);
        }
    }

    public ArrayList<View> getTouchables() {
        ArrayList<View> result = new ArrayList<>();
        addTouchables(result);
        return result;
    }

    public void addKeyboardNavigationClusters(java.util.Collection<View> views, int direction) {
        if (views != null && isKeyboardNavigationCluster() && mVisibility == VISIBLE) {
            views.add(this);
        }
    }

    public boolean isKeyboardNavigationCluster() { return mKeyboardNavigationCluster; }
    public void setKeyboardNavigationCluster(boolean cluster) { mKeyboardNavigationCluster = cluster; }

    public View keyboardNavigationClusterSearch(View currentCluster, int direction) {
        return focusSearch(direction);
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
    public void setNextFocusForwardId(int id) { mNextFocusForwardId = id; }
    public void setNextClusterForwardId(int id) { mNextClusterForwardId = id; }
    public int getNextFocusUpId() { return mNextFocusUpId; }
    public int getNextFocusDownId() { return mNextFocusDownId; }
    public int getNextFocusLeftId() { return mNextFocusLeftId; }
    public int getNextFocusRightId() { return mNextFocusRightId; }
    public int getNextFocusForwardId() { return mNextFocusForwardId; }
    public int getNextClusterForwardId() { return mNextClusterForwardId; }

    public void setEnabled(boolean enabled) {
        if (mEnabled != enabled) {
            mEnabled = enabled;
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
            dispatchSetPressed(pressed);
            refreshDrawableState();
            invalidate();
        }
    }
    public boolean isPressed() { return mPressed; }
    public void setSelected(boolean selected) {
        if (mSelected == selected) return;
        mSelected = selected;
        dispatchSetSelected(selected);
        refreshDrawableState();
        invalidate();
    }
    public boolean isSelected() { return mSelected; }
    public void setActivated(boolean activated) {
        if (mActivated == activated) return;
        mActivated = activated;
        dispatchSetActivated(activated);
        refreshDrawableState();
        invalidate();
    }
    public boolean isActivated() { return mActivated; }

    protected void dispatchSetPressed(boolean pressed) { }
    protected void dispatchSetSelected(boolean selected) { }
    protected void dispatchSetActivated(boolean activated) { }
    public void setHovered(boolean hovered) {
        if (mHovered != hovered) {
            mHovered = hovered;
            onHoverChanged(hovered);
        }
    }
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
    public void buildDrawingCache() { buildDrawingCache(false); }
    public void buildDrawingCache(boolean autoScale) {
        if (!mDrawingCacheEnabled || getWidth() <= 0 || getHeight() <= 0) return;
        if (mDrawingCache == null) {
            mDrawingCache = Bitmap.createBitmap(getWidth(), getHeight(), Bitmap.Config.ARGB_8888);
        }
        draw(new Canvas(mDrawingCache));
    }
    public Bitmap getDrawingCache() { return getDrawingCache(false); }
    public Bitmap getDrawingCache(boolean autoScale) {
        if (!mDrawingCacheEnabled) return null;
        buildDrawingCache(autoScale);
        return mDrawingCache;
    }
    public void setClipToOutline(boolean clipToOutline) { mClipToOutline = clipToOutline; invalidate(); }
    public boolean getClipToOutline() { return mClipToOutline; }
    public void setFilterTouchesWhenObscured(boolean enabled) { }
    public boolean getFilterTouchesWhenObscured() { return false; }
    public void setDuplicateParentStateEnabled(boolean enabled) { }
    public boolean isDuplicateParentStateEnabled() { return false; }

    public void setPadding(int left, int top, int right, int bottom) {
        mPaddingExplicit = true;
        if (mPaddingLeft == left && mPaddingTop == top
                && mPaddingRight == right && mPaddingBottom == bottom) {
            return;
        }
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
        // AOSP：public setBackground 委托给可被覆写的 setBackgroundDrawable，
        // 子类（RoundedImageView 等）常覆写 setBackgroundDrawable 并调用 super。
        setBackgroundDrawable(background);
    }

    public void setBackgroundDrawable(Drawable background) {
        mPlatformDefaultBackground = false;
        nativeSetBackgroundResource(0);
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
        applyBackgroundPadding(background);
        syncBackgroundColorFromDrawable();
        // 背景只作为 VM 状态导出（kPropBackgroundColor/Drawable），
        // 不再把 drawable 绑到宿主控件上。
        requestLayout();
        invalidate();
    }

    private void applyBackgroundPadding(Drawable background) {
        int l = 0, t = 0, r = 0, b = 0;
        if (background != null) {
            android.graphics.Rect padding = new android.graphics.Rect();
            if (background.getPadding(padding)) {
                l = Math.max(0, padding.left);
                t = Math.max(0, padding.top);
                r = Math.max(0, padding.right);
                b = Math.max(0, padding.bottom);
            }
        }
        applyBackgroundPaddingInts(l, t, r, b);
    }

    private void applyBackgroundPaddingInts(int l, int t, int r, int b) {
        if (mPaddingExplicit) return;
        l = Math.max(0, l);
        t = Math.max(0, t);
        r = Math.max(0, r);
        b = Math.max(0, b);
        if (l == mBackgroundPaddingLeft && t == mBackgroundPaddingTop
                && r == mBackgroundPaddingRight && b == mBackgroundPaddingBottom) {
            return;
        }
        mBackgroundPaddingLeft = l;
        mBackgroundPaddingTop = t;
        mBackgroundPaddingRight = r;
        mBackgroundPaddingBottom = b;
        if (mPaddingLeft != l || mPaddingTop != t
                || mPaddingRight != r || mPaddingBottom != b) {
            mPaddingLeft = l;
            mPaddingTop = t;
            mPaddingRight = r;
            mPaddingBottom = b;
            requestLayout();
            invalidate();
        }
    }

    public Drawable getBackground() {
        // VM 背景模型：android:background 的颜色/资源引用在 inflate 或宿主桥接
        // 路径下可能只写入 mBackgroundColor / 资源表，而不生成真实 Drawable。
        // AOSP 里设置过背景的 View.getBackground() 必非 null，调用方（如 Kotlin
        // requireNotNull(background)、DrawableKt.toBitmap）会直接解引用；缺省时
        // 生成颜色对应的 ColorDrawable，保持非 null 契约。
        // AOSP 语义：未设置背景时返回 null（RN 的 ReactViewGroup 依赖这一点判断
        // 是否需要把 ReactViewBackgroundDrawable 直接设为背景；若懒建透明
        // ColorDrawable，会被包成 LayerDrawable 导致背景投影丢失）。
        // 仅当 inflate 路径直接写入过非透明 mBackgroundColor 时补建，维持
        // “设置过颜色的 View 背景非 null”契约。
        if (mBackground == null && mBackgroundColor != 0) {
            mBackground = new ColorDrawable(mBackgroundColor);
        }
        return mBackground;
    }

    public void setBackgroundColor(int color) {
        mBackgroundColor = color;
        setBackground(new ColorDrawable(color));
    }

    public void setBackgroundResource(int resid) {
        Drawable drawable = resid == 0 || mContext == null ? null : mContext.getDrawable(resid);
        setBackground(drawable);
        nativeSetBackgroundResource(resid);
        if (resid != 0 && mContext != null && !mPaddingExplicit
                && mPaddingTop == 0 && mPaddingBottom == 0) {
            int[] pad = android.content.VmContext.drawablePadding(mContext, resid);
            if (pad != null && pad.length == 4) {
                applyBackgroundPaddingInts(pad[0], pad[1], pad[2], pad[3]);
            }
        }
    }

    public void setBackgroundTintList(ColorStateList tint) {
        mBackgroundTintList = tint;
        if (mBackground != null) mBackground.setTintList(tint);
        nativeSetBackgroundTint(tint != null ? tint.getDefaultColor() : 0);
    }

    private native void nativeSetBackgroundTint(int color);

    public ColorStateList getBackgroundTintList() { return mBackgroundTintList; }
    public void setBackgroundTintMode(android.graphics.PorterDuff.Mode tintMode) {
        mBackgroundTintMode = tintMode;
        if (mBackground != null) mBackground.setTintMode(tintMode);
    }
    public android.graphics.PorterDuff.Mode getBackgroundTintMode() { return mBackgroundTintMode; }

    public void setBackgroundTintBlendMode(android.graphics.BlendMode blendMode) {
        mBackgroundTintBlendMode = blendMode;
        if (mBackground != null) mBackground.setTintBlendMode(blendMode);
    }

    public android.graphics.BlendMode getBackgroundTintBlendMode() {
        return mBackgroundTintBlendMode;
    }

    public void setForeground(Drawable foreground) {
        if (mForeground == foreground) return;
        if (mForeground != null) mForeground.setCallback(null);
        mForeground = foreground;
        if (foreground != null) {
            foreground.setCallback(mDrawableCallback);
            if (foreground.isStateful()) foreground.setState(getDrawableState());
        }
        requestLayout();
        invalidate();
    }

    public Drawable getForeground() { return mForeground; }
    public void setForegroundGravity(int gravity) { mForegroundGravity = gravity; }
    public int getForegroundGravity() { return mForegroundGravity; }
    public void setForegroundTintList(ColorStateList tint) {
        mForegroundTintList = tint;
        if (mForeground != null) mForeground.setTintList(tint);
    }
    public ColorStateList getForegroundTintList() { return mForegroundTintList; }
    public void setForegroundTintMode(android.graphics.PorterDuff.Mode mode) {
        mForegroundTintMode = mode;
        if (mForeground != null) mForeground.setTintMode(mode);
    }
    public android.graphics.PorterDuff.Mode getForegroundTintMode() { return mForegroundTintMode; }
    public void setForegroundTintBlendMode(android.graphics.BlendMode mode) {
        mForegroundTintBlendMode = mode;
        if (mForeground != null) mForeground.setTintBlendMode(mode);
    }
    public android.graphics.BlendMode getForegroundTintBlendMode() {
        return mForegroundTintBlendMode;
    }
    public int getSolidColor() { return mBackgroundColor; }
    public void setDrawingCacheBackgroundColor(int color) { mDrawingCacheBackgroundColor = color; }
    public int getDrawingCacheBackgroundColor() { return mDrawingCacheBackgroundColor; }

    /**
     * 把背景 drawable 的当前实心色同步到 mBackgroundColor。
     *
     * <p>场景导出只认 mBackgroundColor / backgroundResourceId 两个字段；selector
     * （StateListDrawable）按状态解析出来的颜色既不在字段里、也不是资源 id，
     * 于是抽屉选中行、按钮按下态等一批组件的背景在桥接侧完全丢失（实测抽屉
     * 所有行 bgColor=0、bgRes=0，连选中行也没有底色）。
     */
    private void syncBackgroundColorFromDrawable() {
        Drawable background = mBackground;
        if (background == null) {
            mBackgroundColor = 0;
            return;
        }
        if (background instanceof ColorDrawable) {
            mBackgroundColor = ((ColorDrawable) background).getColor();
        } else if (background instanceof android.graphics.drawable.GradientDrawable) {
            mBackgroundColor =
                    ((android.graphics.drawable.GradientDrawable) background)
                            .getColor().getDefaultColor();
        } else {
            // 自定义 Drawable/BitmapDrawable 等没有单一实心色，AOSP
            // getSolidColor() 返回 0；不能保留上一次背景颜色。
            mBackgroundColor = 0;
        }
    }

    public void refreshDrawableState() {
        boolean changed = false;
        if (mBackground != null && mBackground.isStateful()) {
            changed |= mBackground.setState(getDrawableState());
            syncBackgroundColorFromDrawable();
        }
        if (mForeground != null && mForeground.isStateful()) {
            changed |= mForeground.setState(getDrawableState());
        }
        drawableStateChanged();
        if (changed) invalidate();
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

    protected void drawableStateChanged() {
    }

    public void drawableHotspotChanged(float x, float y) {
    }

    public void dispatchDrawableHotspotChanged(float x, float y) {
        drawableHotspotChanged(x, y);
    }

    protected int[] onCreateDrawableState(int extraSpace) {
        int[] states = getDrawableState();
        int[] result = new int[states.length + extraSpace];
        System.arraycopy(states, 0, result, 0, states.length);
        return result;
    }

    protected static int[] mergeDrawableStates(int[] baseState, int[] additionalState) {
        int i = baseState.length - 1;
        while (i >= 0 && baseState[i] == 0) i--;
        for (int state : additionalState) {
            if (state != 0) baseState[++i] = state;
        }
        return baseState;
    }

    public void jumpDrawablesToCurrentState() {
        if (mBackground != null) mBackground.jumpToCurrentState();
        if (mForeground != null) mForeground.jumpToCurrentState();
    }

    protected boolean verifyDrawable(Drawable who) {
        return who == mBackground || who == mForeground;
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
        onWindowVisibilityChanged(VISIBLE);
        if (mViewTreeObserver != null) mViewTreeObserver.dispatchOnWindowAttach(true);
        for (OnAttachStateChangeListener listener
                : new ArrayList<>(mOnAttachStateChangeListeners)) {
            listener.onViewAttachedToWindow(this);
        }
    }

    void dispatchDetachedFromWindow() {
        if (!mAttachedToWindow) return;
        onDetachedFromWindow();
        onWindowVisibilityChanged(GONE);
        if (mViewTreeObserver != null) mViewTreeObserver.dispatchOnWindowAttach(false);
        for (OnAttachStateChangeListener listener
                : new ArrayList<>(mOnAttachStateChangeListeners)) {
            listener.onViewDetachedFromWindow(this);
        }
        mAttachedToWindow = false;
        mAttachHandler = null;
    }

    public boolean isAttachedToWindow() { return mAttachedToWindow; }
    public boolean isTemporarilyDetached() { return false; }
    public void setHasTransientState(boolean hasTransientState) {
        if (mHasTransientState != hasTransientState) {
            mHasTransientState = hasTransientState;
            if (mParent != null) mParent.childHasTransientStateChanged(this, hasTransientState);
        }
    }
    public boolean hasTransientState() { return mHasTransientState; }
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
    public boolean hasWindowFocus() { return mHasWindowFocus; }

    public void dispatchWindowFocusChanged(boolean hasFocus) {
        onWindowFocusChanged(hasFocus);
        if (mViewTreeObserver != null) {
            mViewTreeObserver.dispatchOnWindowFocusChange(hasFocus);
        }
    }

    // AOSP View.getWindowToken：附着窗口后返回该窗口的 token（ViewRootImpl.mWindow），
    // 未附着返回 null。ViewPager.populate / Glide / 动画等在 attach 后据此判断窗口就绪。
    private static final java.util.WeakHashMap<View, IBinder> sWindowTokens =
            new java.util.WeakHashMap<>();

    private static IBinder windowTokenForRoot(View root) {
        synchronized (sWindowTokens) {
            IBinder token = sWindowTokens.get(root);
            if (token == null) {
                token = new Binder();
                sWindowTokens.put(root, token);
            }
            return token;
        }
    }

    public IBinder getWindowToken() {
        if (!mAttachedToWindow) return null;
        return windowTokenForRoot(getRootView());
    }

    public IBinder getApplicationWindowToken() {
        return getWindowToken();
    }
    public int getWindowAttachCount() { return mAttachedToWindow ? 1 : 0; }
    public long getUniqueDrawingId() { return System.identityHashCode(this); }
    public android.view.WindowId getWindowId() { return null; }
    public void getWindowVisibleDisplayFrame(Rect outRect) {
        if (outRect == null) return;
        outRect.set(0, 0, getWidth(), getHeight());
    }
    public android.view.Display getDisplay() {
        return mContext == null ? null : mContext.getDisplay();
    }
    // AOSP View.getHandler()：返回该 View 所附着窗口的 Handler（ViewRootImpl.mHandler，
    // 主线程 Looper 上）。Compose WindowRecomposer 等依赖它在 attach 后非空。
    private android.os.Handler mAttachHandler;

    private static int sAttachDiagCount;

    public android.os.Handler getHandler() {
        if (!mAttachedToWindow) {
            if (sAttachDiagCount++ < 20) {
                android.util.Log.i("NestVmViewAttach",
                        "getHandler null: " + getClass().getName() + " mAttached=false");
            }
            return null;
        }
        android.os.Handler h = mAttachHandler;
        if (h == null) {
            android.os.Looper main = android.os.Looper.getMainLooper();
            if (main == null) {
                if (sAttachDiagCount++ < 20) {
                    android.util.Log.i("NestVmViewAttach",
                            "getHandler null: " + getClass().getName() + " mainLooper=null");
                }
                return null;
            }
            h = new android.os.Handler(main);
            mAttachHandler = h;
        }
        return h;
    }
    public void onFinishTemporaryDetach() { }
    public void onStartTemporaryDetach() { }

    public ViewPropertyAnimator animate() {
        return new ViewPropertyAnimator(this);
    }

    public void setAnimation(Animation animation) {
        mAnimation = animation;
    }

    public Animation getAnimation() {
        return (Animation) mAnimation;
    }

    public void startAnimation(Animation animation) {
        setAnimation(animation);
        if (animation != null) {
            animation.start(this);
        }
    }

    public void clearAnimation() {
        if (mAnimation instanceof Animation) {
            ((Animation) mAnimation).cancel();
        }
        mAnimation = null;
    }

    // 投递完全走 VM 内的 Handler（主 Looper 队列），不再回调宿主 ART 线程。
    private static android.os.Handler sPostHandler;

    private static android.os.Handler vmPostHandler() {
        if (sPostHandler == null) {
            try {
                android.os.Looper looper = android.os.Looper.getMainLooper();
                if (looper != null) sPostHandler = new android.os.Handler(looper);
            } catch (Throwable ignored) {
                sPostHandler = null;
            }
        }
        return sPostHandler;
    }

    public boolean post(Runnable action) {
        android.os.Handler handler = vmPostHandler();
        if (handler == null) {
            action.run();
            return true;
        }
        return handler.post(action);
    }

    public boolean postDelayed(Runnable action, long delayMillis) {
        android.os.Handler handler = vmPostHandler();
        if (handler == null) {
            action.run();
            return true;
        }
        return handler.postDelayed(action, delayMillis);
    }

    public void postOnAnimation(Runnable action) {
        postOnAnimationDelayed(action, 0L);
    }

    public void postOnAnimationDelayed(Runnable action, long delayMillis) {
        if (action == null) return;
        try {
            Choreographer.getMainInstance().postFrameCallbackDelayed(
                    new Choreographer.FrameCallback() {
                        @Override
                        public void doFrame(long frameTimeNanos) {
                            action.run();
                        }
                    }, delayMillis);
        } catch (Throwable ignored) {
            action.run();
        }
    }

    public boolean removeCallbacks(Runnable action) {
        android.os.Handler handler = vmPostHandler();
        if (handler != null) handler.removeCallbacks(action);
        return true;
    }

    public <T extends View> T findViewById(int id) {
        return id == NO_ID || mId != id ? null : (T) this;
    }

    public final <T extends View> T requireViewById(int id) {
        T view = this.<T>findViewById(id);
        if (view == null) throw new IllegalArgumentException("ID does not reference a View");
        return view;
    }

    public static View inflate(Context context, int resource, ViewGroup root) {
        return LayoutInflater.from(context).inflate(resource, root);
    }

    public void findViewsWithText(ArrayList<View> outViews, CharSequence searched, int flags) {
        if (outViews == null || searched == null) return;
        if ((flags & FIND_VIEWS_WITH_CONTENT_DESCRIPTION) != 0
                && getContentDescription() != null
                && getContentDescription().toString().toLowerCase().contains(
                        searched.toString().toLowerCase())) {
            outViews.add(this);
        }
    }

    public <T extends View> T findViewWithTag(Object tag) {
        if (tag == null) return null;
        if (mTag == tag || (mTag != null && mTag.equals(tag))) {
            return (T) this;
        }
        if (this instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) this;
            for (int i = 0; i < group.getChildCount(); i++) {
                View child = group.getChildAt(i);
                if (child != null) {
                    T found = child.findViewWithTag(tag);
                    if (found != null) return found;
                }
            }
        }
        return null;
    }

    public void setContentDescription(CharSequence description) {
        mContentDescription = description;
        if (mViewTreeObserver != null) mViewTreeObserver.dispatchOnGlobalLayout();
    }

    public CharSequence getContentDescription() {
        return mContentDescription;
    }

    public void setTooltipText(CharSequence tooltipText) { mTooltipText = tooltipText; }
    public CharSequence getTooltipText() { return mTooltipText; }
    public void setAutofillHints(String... hints) { mAutofillHints = hints == null ? null : hints.clone(); }
    public String[] getAutofillHints() { return mAutofillHints == null ? null : mAutofillHints.clone(); }
    public void setImportantForAutofill(int mode) { mImportantForAutofill = mode; }
    public int getImportantForAutofill() { return mImportantForAutofill; }
    public boolean isImportantForAutofill() {
        return mImportantForAutofill != IMPORTANT_FOR_AUTOFILL_NO
                && mImportantForAutofill != IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS;
    }
    public final android.view.autofill.AutofillId getAutofillId() {
        if (mAutofillId == null) {
            mAutofillId = android.view.autofill.AutofillId.create(this, -1);
        }
        return mAutofillId;
    }
    public void setAutofillId(android.view.autofill.AutofillId autofillId) {
        mAutofillId = autofillId;
    }
    public void setLabelFor(int id) { mLabelFor = id; }
    public int getLabelFor() { return mLabelFor; }

    public void setImportantForAccessibility(int mode) {
        mImportantForAccessibility = mode;
    }

    public int getImportantForAccessibility() {
        return mImportantForAccessibility;
    }

    public boolean isImportantForAccessibility() {
        int importance = getImportantForAccessibility();
        return importance == IMPORTANT_FOR_ACCESSIBILITY_YES
                || (importance == IMPORTANT_FOR_ACCESSIBILITY_AUTO
                    && (isClickable() || isFocusable() || mContentDescription != null));
    }

    public void setAccessibilityLiveRegion(int mode) {
        mAccessibilityLiveRegion = mode;
    }

    public int getAccessibilityLiveRegion() {
        return mAccessibilityLiveRegion;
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

    // AccessibilityDelegate dispatches here, matching AOSP's internal event
    // path. Calling the public methods from the delegate would loop forever:
    // public -> delegate -> public.
    void sendAccessibilityEventInternal(int eventType) {
    }

    void sendAccessibilityEventUncheckedInternal(AccessibilityEvent event) {
    }

    public void setAccessibilityPaneTitle(CharSequence accessibilityPaneTitle) {
        mAccessibilityPaneTitle = accessibilityPaneTitle;
        if (mViewTreeObserver != null) mViewTreeObserver.dispatchOnGlobalLayout();
    }

    public CharSequence getAccessibilityPaneTitle() { return mAccessibilityPaneTitle; }
    public void setStateDescription(CharSequence stateDescription) { mStateDescription = stateDescription; }
    public CharSequence getStateDescription() { return mStateDescription; }
    public void setSupplementalDescription(CharSequence description) {
        mSupplementalDescription = description;
    }
    public CharSequence getSupplementalDescription() { return mSupplementalDescription; }
    public void setAccessibilityHeading(boolean isHeading) { mAccessibilityHeading = isHeading; }
    public boolean isAccessibilityHeading() { return mAccessibilityHeading; }
    public boolean isAccessibilityFocused() { return mAccessibilityFocused; }
    public boolean performAccessibilityAction(int action, Bundle arguments) {
        if (mAccessibilityDelegate != null) {
            return mAccessibilityDelegate.performAccessibilityAction(this, action, arguments);
        }
        return false;
    }
    public AccessibilityNodeProvider getAccessibilityNodeProvider() {
        return mAccessibilityDelegate == null ? null
                : mAccessibilityDelegate.getAccessibilityNodeProvider(this);
    }
    public void setScreenReaderFocusable(boolean screenReaderFocusable) {
        mScreenReaderFocusable = screenReaderFocusable;
    }
    public boolean isScreenReaderFocusable() { return mScreenReaderFocusable; }
    public void setAccessibilityDataSensitive(int mode) { mAccessibilityDataSensitive = mode; }
    public boolean isAccessibilityDataSensitive() { return mAccessibilityDataSensitive == 1; }
    public void setContentSensitivity(int mode) { mContentSensitivity = mode; }
    public boolean isContentSensitive() { return mContentSensitivity == 1; }
    public void setImportantForContentCapture(int mode) { mImportantForContentCapture = mode; }
    public int getImportantForContentCapture() { return mImportantForContentCapture; }
    public boolean isImportantForContentCapture() {
        return mImportantForContentCapture == 1 || mImportantForContentCapture == 0;
    }
    public void setAutoHandwritingEnabled(boolean enabled) { mAutoHandwritingEnabled = enabled; }
    public boolean isAutoHandwritingEnabled() { return mAutoHandwritingEnabled; }
    public void setAccessibilityTraversalBefore(int beforeId) { mAccessibilityTraversalBefore = beforeId; }
    public int getAccessibilityTraversalBefore() { return mAccessibilityTraversalBefore; }
    public void setAccessibilityTraversalAfter(int afterId) { mAccessibilityTraversalAfter = afterId; }
    public int getAccessibilityTraversalAfter() { return mAccessibilityTraversalAfter; }

    public void addChildrenForAccessibility(ArrayList<View> outChildren) {
    }

    public void addExtraDataToAccessibilityNodeInfo(AccessibilityNodeInfo info, String extraDataKey,
                                                    Bundle arguments) {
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

    public void setSystemUiVisibility(int visibility) {
        if (mSystemUiVisibility != visibility) {
            mSystemUiVisibility = visibility;
            VmHostWindowInsets.systemUiVisibility(visibility);
            if (mOnSystemUiVisibilityChangeListener != null) {
                mOnSystemUiVisibilityChangeListener.onSystemUiVisibilityChange(visibility);
            }
        }
    }
    public int getSystemUiVisibility() { return mSystemUiVisibility; }
    public int getWindowSystemUiVisibility() { return mSystemUiVisibility; }
    public int getSourceLayoutResId() { return mSourceLayoutResId; }
    public void setSourceLayoutResId(int sourceLayoutResId) {
        mSourceLayoutResId = sourceLayoutResId;
    }
    public WindowInsetsController getWindowInsetsController() { return new WindowInsetsControllerImpl(); }
    public WindowInsets getRootWindowInsets() { return null; }
    public void setOnApplyWindowInsetsListener(OnApplyWindowInsetsListener listener) {
        mApplyWindowInsetsListener = listener;
    }
    public void requestApplyInsets() { }
    public void setWindowInsetsAnimationCallback(WindowInsetsAnimation.Callback callback) {
        if (mWindowInsetsAnimationCallback == callback) return;
        if (mWindowInsetsAnimationCallback != null) {
            dispatchWindowInsetsAnimationEnd(new WindowInsetsAnimation(0, null, 0));
        }
        mWindowInsetsAnimationCallback = callback;
    }
    public WindowInsetsAnimation.Callback getWindowInsetsAnimationCallback() {
        return mWindowInsetsAnimationCallback;
    }
    public void dispatchWindowInsetsAnimationPrepare(WindowInsetsAnimation animation) {
        if (mWindowInsetsAnimationCallback != null) {
            mWindowInsetsAnimationCallback.onPrepare(animation);
        }
    }
    public WindowInsetsAnimation.Bounds dispatchWindowInsetsAnimationStart(
            WindowInsetsAnimation animation, WindowInsetsAnimation.Bounds bounds) {
        return mWindowInsetsAnimationCallback == null
                ? bounds : mWindowInsetsAnimationCallback.onStart(animation, bounds);
    }
    public WindowInsets dispatchWindowInsetsAnimationProgress(
            WindowInsets insets, java.util.List<WindowInsetsAnimation> runningAnimations) {
        return mWindowInsetsAnimationCallback == null
                ? insets : mWindowInsetsAnimationCallback.onProgress(insets, runningAnimations);
    }
    public void dispatchWindowInsetsAnimationEnd(WindowInsetsAnimation animation) {
        if (mWindowInsetsAnimationCallback != null) {
            mWindowInsetsAnimationCallback.onEnd(animation);
        }
    }
    public void requestFitSystemWindows() {
        if (mParent != null) mParent.requestFitSystemWindows();
    }
    private int mLastFitsInsetLeft;
    private int mLastFitsInsetTop;
    private int mLastFitsInsetRight;
    private int mLastFitsInsetBottom;

    public WindowInsets onApplyWindowInsets(WindowInsets insets) {
        if (!mFitsSystemWindows || insets == null) return insets;
        int l = insets.getSystemWindowInsetLeft();
        int t = insets.getSystemWindowInsetTop();
        int r = insets.getSystemWindowInsetRight();
        int b = insets.getSystemWindowInsetBottom();
        // AOSP View.applyInsets：fitsSystemWindows 用系统窗口 inset 替换
        // View 自身的 padding（不是叠加 XML padding）。
        if (l != mPaddingLeft || t != mPaddingTop
                || r != mPaddingRight || b != mPaddingBottom) {
            setPadding(l, t, r, b);
        }
        return insets.consumeSystemWindowInsets();
    }
    private OnApplyWindowInsetsListener mApplyWindowInsetsListener;

    public WindowInsets dispatchApplyWindowInsets(WindowInsets insets) {
        WindowInsets result = mApplyWindowInsetsListener == null
                ? onApplyWindowInsets(insets)
                : mApplyWindowInsetsListener.onApplyWindowInsets(this, insets);
        return result == null ? insets : result;
    }

    public WindowInsets computeSystemWindowInsets(WindowInsets in, Rect outLocalInsets) {
        if (outLocalInsets == null) return in;
        outLocalInsets.set(in.getSystemWindowInsetLeft(), in.getSystemWindowInsetTop(),
                in.getSystemWindowInsetRight(), in.getSystemWindowInsetBottom());
        return in.consumeSystemWindowInsets();
    }

    protected boolean fitSystemWindows(Rect insets) {
        if (!mFitsSystemWindows || insets == null) return false;
        setPadding(mPaddingLeft + insets.left, mPaddingTop + insets.top,
                mPaddingRight + insets.right, mPaddingBottom + insets.bottom);
        return true;
    }
    public void setFitsSystemWindows(boolean fitSystemWindows) {
        mFitsSystemWindows = fitSystemWindows;
        mFitsSystemWindows = fitSystemWindows;
    }
    public boolean getFitsSystemWindows() {
        return mFitsSystemWindows;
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
    public void setOutlineAmbientShadowColor(int color) {
        mOutlineAmbientShadowColor = color;
        invalidate();
    }
    public int getOutlineAmbientShadowColor() { return mOutlineAmbientShadowColor; }
    public void setOutlineSpotShadowColor(int color) {
        mOutlineSpotShadowColor = color;
        invalidate();
    }
    public int getOutlineSpotShadowColor() { return mOutlineSpotShadowColor; }

    public void setStateListAnimator(android.animation.StateListAnimator animator) {
        if (mStateListAnimator == animator) return;
        if (mStateListAnimator != null) mStateListAnimator.setTarget(null);
        mStateListAnimator = animator;
        if (animator != null) animator.setTarget(this);
    }

    public android.animation.StateListAnimator getStateListAnimator() {
        return mStateListAnimator;
    }

    public void setPointerIcon(PointerIcon pointerIcon) { mPointerIcon = pointerIcon; }
    public PointerIcon getPointerIcon() { return mPointerIcon; }
    public PointerIcon onResolvePointerIcon(MotionEvent event, int pointerIndex) {
        return mPointerIcon;
    }

    public void setFocusedByDefault(boolean focusedByDefault) {
        mFocusedByDefault = focusedByDefault;
        if (focusedByDefault) mFocusable = true;
    }
    public boolean isFocusedByDefault() { return mFocusedByDefault; }
    public void setRevealOnFocusHint(boolean revealOnFocus) { mRevealOnFocusHint = revealOnFocus; }
    public boolean getRevealOnFocusHint() { return mRevealOnFocusHint; }
    public void setForceDarkAllowed(boolean allow) { mForceDarkAllowed = allow; }
    public boolean isForceDarkAllowed() { return mForceDarkAllowed; }
    public void setDefaultFocusHighlightEnabled(boolean enabled) {
        mDefaultFocusHighlightEnabled = enabled;
        invalidate();
    }
    public boolean getDefaultFocusHighlightEnabled() { return mDefaultFocusHighlightEnabled; }

    public void setClipBounds(Rect clipBounds) {
        mClipBounds = clipBounds == null ? null : new Rect(clipBounds);
        invalidate();
    }
    public Rect getClipBounds() { return mClipBounds == null ? null : new Rect(mClipBounds); }
    public boolean getClipBounds(Rect outRect) {
        if (mClipBounds == null || outRect == null) return false;
        outRect.set(mClipBounds);
        return true;
    }

    public void setSystemGestureExclusionRects(java.util.List<Rect> rects) {
        mSystemGestureExclusionRects = rects == null
                ? new ArrayList<Rect>() : new ArrayList<>(rects);
    }
    public java.util.List<Rect> getSystemGestureExclusionRects() {
        return new ArrayList<>(mSystemGestureExclusionRects);
    }

    public void setRequestedFrameRate(float frameRate) { mRequestedFrameRate = frameRate; }
    public float getRequestedFrameRate() { return mRequestedFrameRate; }
    public void propagateRequestedFrameRate(float frameRate, boolean propagate) {
        mRequestedFrameRate = frameRate;
    }

    public boolean isInEditMode() { return false; }
    public boolean isHardwareAccelerated() { return true; }
    public CharSequence getAccessibilityClassName() { return View.class.getName(); }

    public void getDrawingRect(Rect outRect) {
        if (outRect != null) outRect.set(0, 0, getWidth(), getHeight());
    }

    public void getHitRect(Rect outRect) {
        if (outRect != null) outRect.set(mLeft, mTop, mRight, mBottom);
    }

    public void getFocusedRect(Rect r) {
        getDrawingRect(r);
    }

    public boolean getLocalVisibleRect(Rect r) {
        if (r == null) return false;
        r.set(0, 0, getWidth(), getHeight());
        return getWidth() > 0 && getHeight() > 0;
    }

    public boolean getGlobalVisibleRect(Rect r) {
        return getGlobalVisibleRect(r, null);
    }

    public boolean getGlobalVisibleRect(Rect r, android.graphics.Point globalOffset) {
        if (r == null || !isShown() || getWidth() <= 0 || getHeight() <= 0) return false;
        int[] location = new int[2];
        getLocationOnScreen(location);
        r.set(location[0], location[1],
                location[0] + getWidth(), location[1] + getHeight());
        if (globalOffset != null) globalOffset.set(location[0], location[1]);
        return true;
    }

    public void getLocationOnScreen(int[] outLocation) {
        getLocationInWindow(outLocation);
    }

    public void getLocationInSurface(int[] outLocation) {
        getLocationInWindow(outLocation);
    }

    public boolean gatherTransparentRegion(android.graphics.Region region) {
        if (region == null || mVisibility != VISIBLE) return false;
        int[] location = new int[2];
        getLocationInWindow(location);
        Rect bounds = new Rect(location[0], location[1],
                location[0] + getWidth(), location[1] + getHeight());
        region.op(bounds, android.graphics.Region.Op.DIFFERENCE);
        return true;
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
    public boolean onSetAlpha(int alpha) { return false; }
    protected void onAnimationStart() { }
    protected void onAnimationEnd() { }
    /** @hide Internal bridge for legacy View animations hosted in android.view.animation. */
    public void dispatchLegacyAnimationStart() { onAnimationStart(); }
    /** @hide Internal bridge for legacy View animations hosted in android.view.animation. */
    public void dispatchLegacyAnimationEnd() { onAnimationEnd(); }
    public boolean hasOverlappingRendering() { return mOverlappingRendering; }
    public final boolean getHasOverlappingRendering() { return hasOverlappingRendering(); }
    public void forceHasOverlappingRendering(boolean hasOverlappingRendering) {
        mOverlappingRendering = hasOverlappingRendering;
    }
    public boolean canScrollHorizontally(int direction) {
        // AOSP View.canScrollHorizontally：基于 computeHorizontalScroll* 语义。
        final int offset = computeHorizontalScrollOffset();
        final int range = computeHorizontalScrollRange() - computeHorizontalScrollExtent();
        if (range == 0) return false;
        if (direction < 0) return offset > 0;
        return offset < range - 1;
    }

    public boolean canScrollVertically(int direction) {
        // AOSP View.canScrollVertically：基于 computeVerticalScroll* 语义。
        final int offset = computeVerticalScrollOffset();
        final int range = computeVerticalScrollRange() - computeVerticalScrollExtent();
        if (range == 0) return false;
        if (direction < 0) return offset > 0;
        return offset < range - 1;
    }
    public int getAutofillType() { return 0; }
    public AutofillValue getAutofillValue() { return null; }
    public void autofill(AutofillValue value) { }
    public int getDrawingCacheQuality() { return DRAWING_CACHE_QUALITY_AUTO; }
    public void setDrawingCacheQuality(int quality) { }
    public void destroyDrawingCache() {
        if (mDrawingCache != null) {
            mDrawingCache.recycle();
            mDrawingCache = null;
        }
    }
    public boolean isInTouchMode() { return true; }
    public Object getViewRootImpl() { return null; }
    public int getContentSensitivity() { return mContentSensitivity; }
    public int getExplicitStyle() { return mExplicitStyle; }
    public int[] getAttributeResolutionStack(int attribute) {
        return new int[0];
    }
    public java.util.Map<Integer, Integer> getAttributeSourceResourceMap() {
        return new java.util.HashMap<>(mAttributeSourceResourceMap);
    }
    public KeyEvent.DispatcherState getKeyDispatcherState() { return null; }
    public void dispatchStartTemporaryDetach() { onStartTemporaryDetach(); }
    public void dispatchFinishTemporaryDetach() { onFinishTemporaryDetach(); }
    public boolean dispatchUnhandledMove(View focused, int direction) {
        return mParent != null && mParent.focusSearch(focused, direction) != null;
    }
    public void requestUnbufferedDispatch(MotionEvent event) {
        mUnbufferedDispatchRequested = true;
    }
    public void dispatchSystemUiVisibilityChanged(int visibility) {
        onWindowSystemUiVisibilityChanged(visibility);
        if (mOnSystemUiVisibilityChangeListener != null) {
            mOnSystemUiVisibilityChangeListener.onSystemUiVisibilityChange(visibility);
        }
    }
    public void dispatchWindowSystemUiVisiblityChanged(int visibility) {
        onWindowSystemUiVisibilityChanged(visibility);
    }
    public void onWindowSystemUiVisibilityChanged(int visible) { }
    public void setLayerPaint(Paint paint) {
        mLayerPaint = paint;
        invalidate();
    }
    public void setPreferKeepClear(boolean preferKeepClear) { mPreferKeepClear = preferKeepClear; }
    public boolean isPreferKeepClear() { return mPreferKeepClear; }
    public void setPreferKeepClearRects(java.util.List<Rect> rects) {
        setSystemGestureExclusionRects(rects);
    }
    public java.util.List<Rect> getPreferKeepClearRects() {
        return getSystemGestureExclusionRects();
    }
    public void setFrameContentVelocity(float pixelsPerSecond) {
        mFrameContentVelocity = Math.max(0f, pixelsPerSecond);
    }
    public float getFrameContentVelocity() { return mFrameContentVelocity; }
    public void setHandwritingBoundsOffsets(float left, float top, float right, float bottom) {
        mHandwritingOffsetLeft = left;
        mHandwritingOffsetTop = top;
        mHandwritingOffsetRight = right;
        mHandwritingOffsetBottom = bottom;
    }
    public float getHandwritingBoundsOffsetLeft() { return mHandwritingOffsetLeft; }
    public float getHandwritingBoundsOffsetTop() { return mHandwritingOffsetTop; }
    public float getHandwritingBoundsOffsetRight() { return mHandwritingOffsetRight; }
    public float getHandwritingBoundsOffsetBottom() { return mHandwritingOffsetBottom; }
    public void setIsHandwritingDelegate(boolean isHandwritingDelegate) {
        mHandwritingDelegate = isHandwritingDelegate;
    }
    public boolean isHandwritingDelegate() { return mHandwritingDelegate; }
    public void setHandwritingDelegateFlags(int flags) { mHandwritingDelegateFlags = flags; }
    public int getHandwritingDelegateFlags() { return mHandwritingDelegateFlags; }
    public void setAllowedHandwritingDelegatePackage(String allowedPackageName) {
        mAllowedHandwritingDelegatePackage = allowedPackageName;
    }
    public String getAllowedHandwritingDelegatePackageName() {
        return mAllowedHandwritingDelegatePackage;
    }
    public void setAllowedHandwritingDelegatorPackage(String allowedPackageName) {
        mAllowedHandwritingDelegatorPackage = allowedPackageName;
    }
    public String getAllowedHandwritingDelegatorPackageName() {
        return mAllowedHandwritingDelegatorPackage;
    }
    public void setHandwritingDelegatorCallback(Runnable callback) {
        mHandwritingDelegatorCallback = callback;
    }
    public Runnable getHandwritingDelegatorCallback() {
        return mHandwritingDelegatorCallback;
    }
    public void setIsCredential(boolean isCredential) { mCredential = isCredential; }
    public boolean isCredential() { return mCredential; }
    public void setPendingCredentialRequest(
            android.credentials.GetCredentialRequest request,
            android.os.OutcomeReceiver<android.credentials.GetCredentialResponse,
                    android.credentials.GetCredentialException> callback) {
        mPendingCredentialRequest = request;
        mPendingCredentialCallback = callback;
    }
    public android.credentials.GetCredentialRequest getPendingCredentialRequest() {
        return mPendingCredentialRequest;
    }
    public android.os.OutcomeReceiver<android.credentials.GetCredentialResponse,
            android.credentials.GetCredentialException> getPendingCredentialCallback() {
        return mPendingCredentialCallback;
    }
    public void clearPendingCredentialRequest() {
        mPendingCredentialRequest = null;
        mPendingCredentialCallback = null;
    }
    public boolean isVisibleToUserForAutofill(int virtualId) { return isShown(); }

    public void dispatchProvideStructure(ViewStructure structure) {
        if (structure != null) onProvideStructure(structure);
    }

    public void dispatchProvideAutofillStructure(ViewStructure structure, int flags) {
        if (structure != null) onProvideAutofillStructure(structure, flags);
    }

    public void onProvideStructure(ViewStructure structure) { }
    public void onProvideAutofillStructure(ViewStructure structure, int autofillFlags) { }
    public void onProvideContentCaptureStructure(ViewStructure structure, int flags) { }
    public void onProvideVirtualStructure(ViewStructure structure) { }
    public void onProvideAutofillVirtualStructure(ViewStructure structure, int flags) { }

    public void dispatchScrollCaptureSearch(
            Rect localVisibleRect, android.graphics.Point windowOffset,
            java.util.function.Consumer<ScrollCaptureTarget> targets) {
        onScrollCaptureSearch(localVisibleRect, windowOffset, targets);
    }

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
    private int mDescendantFocusability = FOCUS_BEFORE_DESCENDANTS;

    public void setDescendantFocusability(int focusability) {
        mDescendantFocusability = focusability;
    }

    public int getDescendantFocusability() { return mDescendantFocusability; }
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
        // AOSP: any drawable bound to a View (background/foreground/ImageView
        // content) requests a redraw through its callback. ImageView installs
        // itself as the callback for its content drawable (asynchronous image
        // components update the hierarchy after the first layout), so ignoring
        // non-background drawables leaves loaded images undrawn.
        // Ignore invalidations emitted from inside a draw pass: an animated
        // drawable invalidating itself on every frame would otherwise force an
        // endless traversal loop and starve the guest main thread. The host
        // frame loop keeps driving those animations; one-shot async content
        // swaps (Fresco image arrival) happen outside draw and still redraw.
        if (mDrawDepth > 0) return;
        invalidate();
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

    public void createContextMenu(ContextMenu menu) {
        if (mOnCreateContextMenuListener != null) {
            mOnCreateContextMenuListener.onCreateContextMenu(menu, this, getContextMenuInfo());
        }
    }

    protected ContextMenu.ContextMenuInfo getContextMenuInfo() { return null; }

    public ActionMode startActionMode(ActionMode.Callback callback) {
        return mParent == null ? null : mParent.startActionModeForChild(this, callback);
    }

    public ActionMode startActionMode(ActionMode.Callback callback, int type) {
        return mParent == null ? null : mParent.startActionModeForChild(this, callback, type);
    }

    public boolean requestRectangleOnScreen(Rect rectangle) {
        return requestRectangleOnScreen(rectangle, false);
    }

    public boolean requestRectangleOnScreen(Rect rectangle, boolean immediate) {
        return mParent != null && mParent.requestChildRectangleOnScreen(this, rectangle, immediate);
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
        public void sendAccessibilityEvent(View host, int eventType) {
            host.sendAccessibilityEventInternal(eventType);
        }
        public void sendAccessibilityEventUnchecked(View host, AccessibilityEvent event) {
            host.sendAccessibilityEventUncheckedInternal(event);
        }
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
