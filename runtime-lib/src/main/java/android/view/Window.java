package android.view;
import android.os.IBinder;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.util.TypedValue;
import android.view.KeyEvent;
import android.view.MotionEvent;

/**
 * 窗口（AOSP android.view.Window 公开面；§31.7 C 档 lib 骨架——窗口归属/样式
 * 字段态 + 请求面；真窗口系统归桥接层）。
 */
public class Window {

    public interface OnRestrictedCaptionAreaChangedListener {
        void onRestrictedCaptionAreaChanged(android.graphics.Rect rect);
    }

    private WindowInsetsController mInsetsController;
    private android.window.OnBackInvokedDispatcher mBackInvokedDispatcher;

    // ---- VM 单窗口桥接面（Dialog 内容树经快照导出 -> 宿主物化叠加）----
    // AOSP 真实 WindowManager 归桥接层：这里保存内容树与窗口布局意图，
    // Dialog.show/dismiss 经 VmLayoutHost 通知 VM 登记/摘除窗口根。
    private View mContentView;
    private int mLayoutWidth = ViewGroup.LayoutParams.WRAP_CONTENT;
    private int mLayoutHeight = ViewGroup.LayoutParams.WRAP_CONTENT;
    private int mLayoutGravity = -1;
    private Drawable mBackgroundDrawable;
    // 框架 ActionBar（Activity.getActionBar 请求时创建；对齐 PhoneWindow.installDecor）。
    private android.app.ActionBar mActionBar;
    private View mActionBarRoot;

    /**
     * AOSP API 30：系统栏外观/行为控制器（VM 面 no-op 单例）。
     * 惰性创建：VM 的 Window 实例由 AllocObject 直接分配、不跑 <init>，
     * 字段初始化器不会执行——首次取用时就地补。
     */
    public WindowInsetsController getInsetsController() {
        if (mInsetsController == null) {
            mInsetsController = new WindowInsetsControllerImpl();
        }
        return mInsetsController;
    }

    /** AOSP API 33+：Window.getOnBackInvokedDispatcher 恒非空。 */
    public android.window.OnBackInvokedDispatcher getOnBackInvokedDispatcher() {
        if (mBackInvokedDispatcher == null) {
            mBackInvokedDispatcher = new android.window.WindowOnBackInvokedDispatcher();
        }
        return mBackInvokedDispatcher;
    }

    /** 窗口回调（AOSP Window.Callback）。 */
    public interface Callback {
        boolean dispatchKeyEvent(KeyEvent event);

        boolean dispatchKeyShortcutEvent(KeyEvent event);

        boolean dispatchTouchEvent(MotionEvent event);

        boolean dispatchTrackballEvent(MotionEvent event);

        boolean dispatchGenericMotionEvent(MotionEvent event);

        boolean dispatchPopulateAccessibilityEvent(android.view.accessibility.AccessibilityEvent event);

        View onCreatePanelView(int featureId);

        boolean onCreatePanelMenu(int featureId, Menu menu);

        boolean onPreparePanel(int featureId, View view, Menu menu);

        boolean onMenuOpened(int featureId, Menu menu);

        boolean onMenuItemSelected(int featureId, MenuItem item);

        void onWindowAttributesChanged(WindowManager.LayoutParams attrs);

        void onContentChanged();

        void onWindowFocusChanged(boolean hasFocus);

        void onAttachedToWindow();

        void onDetachedFromWindow();

        void onPanelClosed(int featureId, Menu menu);

        boolean onSearchRequested();

        boolean onSearchRequested(android.view.accessibility.AccessibilityEvent searchEvent);

        android.view.ActionMode onWindowStartingActionMode(ActionMode.Callback callback);

        void onActionModeStarted(ActionMode mode);

        void onActionModeFinished(ActionMode mode);
    }

    public static final int FEATURE_OPTIONS_PANEL = 0;
    public static final int FEATURE_NO_TITLE = 1;
    public static final int FEATURE_PROGRESS = 2;
    public static final int FEATURE_INDETERMINATE_PROGRESS = 3;
    public static final int FEATURE_LEFT_ICON = 4;
    public static final int FEATURE_RIGHT_ICON = 5;
    public static final int FEATURE_ACTION_BAR = 8;
    public static final int FEATURE_ACTION_BAR_OVERLAY = 9;
    public static final int FEATURE_ACTION_MODE_OVERLAY = 10;
    public static final int FEATURE_CONTEXT_MENU = 6;

    public static final int ID_ANDROID_CONTENT = 0x01020002;

    private final Context mContext;
    private Callback mCallback;
    private WindowManager mWindowManager;
    private CharSequence mTitle;

    public Window(Context context) {
        this.mContext = context;
    }

    public final Context getContext() {
        return this.mContext;
    }

    public void setWindowManager(WindowManager wm, IBinder appToken, String appName,
                                 boolean hardwareAccelerated) {
        this.mWindowManager = wm;
    }

    public WindowManager getWindowManager() {
        if (mWindowManager == null && mContext != null) {
            Object service = mContext.getSystemService(Context.WINDOW_SERVICE);
            if (service instanceof WindowManager) {
                mWindowManager = (WindowManager) service;
            }
        }
        return this.mWindowManager;
    }

    public void setCallback(Callback callback) {
        this.mCallback = callback;
    }

    public Callback getCallback() {
        return this.mCallback;
    }

    public void setChildDrawable(int featureId, Drawable drawable) {
    }

    public void setChildInt(int featureId, int value) {
    }

    private boolean mRequestedNoTitle;
    private boolean mRequestedActionBar;

    private static final int ATTR_WINDOW_NO_TITLE = 16842838;
    private static final int ATTR_WINDOW_ACTION_BAR = 16843469;
    private static final int ATTR_WINDOW_OPT_OUT_EDGE_TO_EDGE = 16844442;

    private boolean resolveThemeBoolean(int attr, boolean defaultValue) {
        if (mContext == null) return defaultValue;
        android.content.res.Resources.Theme theme = mContext.getTheme();
        if (theme == null) return defaultValue;
        TypedValue value = new TypedValue();
        if (!theme.resolveAttribute(attr, value, true)) return defaultValue;
        if (value.type == TypedValue.TYPE_INT_BOOLEAN) return value.data != 0;
        return defaultValue;
    }

    private boolean shouldShowFrameworkActionBar() {
        if (hasAppCompatSubDecor()) return false;
        if (mRequestedNoTitle) return false;
        if (resolveThemeBoolean(ATTR_WINDOW_NO_TITLE, false)) return false;
        boolean themeActionBar = resolveThemeBoolean(ATTR_WINDOW_ACTION_BAR, true);
        return themeActionBar || mRequestedActionBar;
    }

    private boolean mThemeSystemBarsApplied;

    /** 按当前 Activity 主题同步状态栏图标明暗（AOSP DecorView 初态）。 */
    public void applyThemeSystemBars() {
        if (mThemeSystemBarsApplied || mContext == null) return;
        mThemeSystemBarsApplied = true;
        boolean light = android.content.VmContext.themeBoolAttribute(
                mContext, 0x010104e0, false);
        VmHostWindowInsets.appearance(
                light ? WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS : 0,
                WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS);
    }

    /** 向内容根分发系统栏 insets，由 fitsSystemWindows 视图消费为内边距。 */
    private void dispatchContentInsets(View content, int left, int top, int right, int bottom) {
        if (content == null) return;
        WindowInsets insets = new WindowInsets.Builder()
                .setSystemWindowInsets(android.graphics.Insets.of(left, top, right, bottom))
                .build();
        content.dispatchApplyWindowInsets(insets);
    }

    /** AOSP PhoneWindow.installDecor 默认按主题安装框架 ActionBar。 */
    public void ensureActionBarForContent() {
        applyThemeSystemBars();
        if (!shouldShowFrameworkActionBar()) {
            if (mCallback instanceof android.app.Activity) {
                android.app.Activity activity = (android.app.Activity) mCallback;
                View content = activity.mContentView;
                if (content != null) {
                    int statusH = resolveStatusBarInsetPx();
                    int navH = resolveNavigationBarInsetPx();
                    dispatchContentInsets(content, 0, statusH, 0, navH);
                }
            }
            return;
        }
        if (mActionBar == null) {
            mActionBar = new android.app.ActionBar();
            mActionBar.attach(this);
        }
        installActionBar();
    }

    public boolean hasFeature(int feature) {
        if (feature == FEATURE_NO_TITLE) {
            return mRequestedNoTitle || resolveThemeBoolean(ATTR_WINDOW_NO_TITLE, false);
        }
        if (feature == FEATURE_ACTION_BAR) {
            return !hasFeature(FEATURE_NO_TITLE) && shouldShowFrameworkActionBar();
        }
        if (feature == FEATURE_ACTION_BAR_OVERLAY) return false;
        return false;
    }

    public boolean requestFeature(int featureId) {
        if (featureId == FEATURE_NO_TITLE) {
            mRequestedNoTitle = true;
            mRequestedActionBar = false;
            return true;
        } else if (featureId == FEATURE_ACTION_BAR || featureId == FEATURE_ACTION_BAR_OVERLAY) {
            mRequestedActionBar = true;
            mRequestedNoTitle = false;
            return true;
        }
        return true;
    }

    public void setFlags(int flags, int mask) {
        WindowManager.LayoutParams attrs = getAttributes();
        attrs.flags = (attrs.flags & ~mask) | (flags & mask);
        dispatchWindowAttributesChanged();
    }

    public void addFlags(int flags) {
        getAttributes().flags |= flags;
        dispatchWindowAttributesChanged();
    }

    public void clearFlags(int flags) {
        getAttributes().flags &= ~flags;
        dispatchWindowAttributesChanged();
    }

    private int mStatusBarColor = 0;
    private int mNavigationBarColor = 0;

    public void setStatusBarColor(int color) {
        mStatusBarColor = color;
        VmHostWindowInsets.statusBarColor(color);
    }

    public int getStatusBarColor() {
        return mStatusBarColor;
    }

    public void setNavigationBarColor(int color) {
        mNavigationBarColor = color;
    }

    public int getNavigationBarColor() {
        return mNavigationBarColor;
    }

    public void setTitle(CharSequence title) {
        this.mTitle = title;
    }

    public void setTitle(int titleId) {
    }

    public CharSequence getTitle() {
        return this.mTitle;
    }

    private View mDecor;

    /**
     * AOSP：decor 是窗口根容器。AppCompatDelegate 等在 {@link #setContentView}
     * 之前就会取 decorView（installWindowFactory / applyDayNight），返回 null 会
     * 直接 NPE。有内容树时仍返回内容树，保持既有桥接语义不变。
     */
    /**
     * AppCompat（androidx）自管 support ActionBar，其主题关闭了框架 ActionBar
     * （windowActionBar=false / windowNoTitle=true）。此时 AOSP PhoneWindow.getActionBar()
     * 返回 null；若 VM 仍安装框架 ActionBar，会把 AppCompat subDecor 再次包壳并通过
     * Activity.setContentView 动态派发回 delegate，形成 view 树环。
     */
    private boolean hasAppCompatSubDecor() {
        if (!(mCallback instanceof android.app.Activity)) return false;
        View content = ((android.app.Activity) mCallback).mContentView;
        if (content == null) return false;
        String n = content.getClass().getName();
        return n.startsWith("androidx.appcompat.widget.FitWindows")
                || n.equals("androidx.appcompat.widget.ContentFrameLayout");
    }

    /** AOSP PhoneWindow.getActionBar：按需安装框架 ActionBar 并包裹 Activity 内容。 */
    public android.app.ActionBar getActionBar() {
        if (hasAppCompatSubDecor()) return null;
        if (mActionBar == null) {
            mActionBar = new android.app.ActionBar();
            mActionBar.attach(this);
        }
        installActionBar();
        return mActionBar;
    }

    private boolean isDescendantOf(View ancestor, View view) {
        View cur = view;
        while (cur != null) {
            if (cur == ancestor) return true;
            View parent = cur.getParent() instanceof View ? (View) cur.getParent() : null;
            cur = parent;
        }
        return false;
    }

    /** Activity.setTitle 同步已存在的框架 ActionBar 标题。 */
    public void updateActionBarTitle(CharSequence title) {
        if (mActionBar != null) mActionBar.setTitle(title);
    }

    private int resolveNavigationBarInsetPx() {
        try {
            if (mContext != null && mContext.getResources() != null) {
                // 公共框架资源 android:dimen/navigation_bar_height（VM 资源桥接
                // 返回宿主实测导航栏高度）。
                int h = mContext.getResources().getDimensionPixelSize(0x01050242);
                if (h > 0) return h;
            }
        } catch (Throwable ignored) {
        }
        return 0;
    }

    private int resolveStatusBarInsetPx() {
        try {
            WindowManager.LayoutParams attrs = getAttributes();
            if (attrs != null
                    && (attrs.flags & WindowManager.LayoutParams.FLAG_FULLSCREEN) != 0) {
                return 0;
            }
            if (mContext != null && mContext.getResources() != null) {
                // 公共框架资源 android:dimen/status_bar_height，VM 资源桥接会返回宿主实测值。
                int h = mContext.getResources().getDimensionPixelSize(0x01050303);
                if (h > 0) return h;
            }
        } catch (Throwable ignored) {
        }
        return 0;
    }

    private static boolean isEdgeToEdgeEnforced(android.app.Activity activity) {
        try {
            android.content.pm.ApplicationInfo info = activity.getApplicationInfo();
            return info != null && info.targetSdkVersion >= 35;
        } catch (Throwable ignored) {
            return false;
        }
    }

    private void installActionBar() {
        if (mActionBar == null) return;
        if (!(mCallback instanceof android.app.Activity)) return;
        android.app.Activity activity = (android.app.Activity) mCallback;
        View content = activity.mContentView;
        if (content == null) return;
        if (mActionBarRoot != null) {
            if (content == mActionBarRoot || isDescendantOf(mActionBarRoot, content)) return;
            View barView = mActionBar.getBarView();
            if (barView.getParent() instanceof ViewGroup) {
                ((ViewGroup) barView.getParent()).removeView(barView);
            }
            mActionBarRoot = null;
        }
        int barH = mActionBar.getBarHeightPx();
        int statusH = resolveStatusBarInsetPx();
        int navH = resolveNavigationBarInsetPx();
        boolean optOutEdgeToEdge = resolveThemeBoolean(
                ATTR_WINDOW_OPT_OUT_EDGE_TO_EDGE, false);
        boolean edgeToEdge = isEdgeToEdgeEnforced(activity) && !optOutEdgeToEdge;
        android.widget.FrameLayout wrapper = new android.widget.FrameLayout(activity);
        ViewGroup parent = content.getParent() instanceof ViewGroup
                ? (ViewGroup) content.getParent() : null;
        if (parent != null) parent.removeView(content);
        // AOSP：内容根以其 XML LayoutParams 挂到 decor 内容容器下；只有缺省时
        // 才按 MATCH_PARENT 处理，不能把根视图的 wrap_content 改写成撑满。
        ViewGroup.LayoutParams contentLp = content.getLayoutParams();
        int contentW = contentLp != null ? contentLp.width : ViewGroup.LayoutParams.MATCH_PARENT;
        int contentH = contentLp != null ? contentLp.height : ViewGroup.LayoutParams.MATCH_PARENT;
        int contentMl = 0, contentMt = 0, contentMr = 0, contentMb = 0;
        if (contentLp instanceof ViewGroup.MarginLayoutParams) {
            ViewGroup.MarginLayoutParams mlp = (ViewGroup.MarginLayoutParams) contentLp;
            contentMl = mlp.leftMargin;
            contentMt = mlp.topMargin;
            contentMr = mlp.rightMargin;
            contentMb = mlp.bottomMargin;
        }
        android.widget.FrameLayout.LayoutParams lp =
                new android.widget.FrameLayout.LayoutParams(contentW, contentH);
        lp.leftMargin = contentMl;
        lp.topMargin = contentMt;
        lp.rightMargin = contentMr;
        lp.bottomMargin = contentMb;
        android.widget.FrameLayout.LayoutParams barLp;
        if (edgeToEdge) {
            // Android 15 起 targetSdk >= 35 默认强制 edge-to-edge：仅窗口装饰背景
            // 延伸到系统栏区域，框架 ActionBar 仍占据 content 上方空间（AOSP
            // screen_action_bar 纵向堆叠），内容根不能覆盖 ActionBar 区域。
            mActionBar.setStatusBarInset(statusH);
            lp.topMargin = contentMt + barH + statusH;
            wrapper.addView(content, lp);
            barLp = new android.widget.FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, barH + statusH);
            wrapper.addView(mActionBar.getBarView(), barLp);
        } else {
            // 传统 decorFitsSystemWindows（targetSdk < 35 或主题声明
            // windowOptOutEdgeToEdgeEnforcement）：decor 内容区从状态栏下开始、
            // 到导航栏上结束，ActionBar 位于内容区顶部，状态栏/导航栏各自保留
            // 背景区域。
            mActionBar.setStatusBarInset(0);
            barLp = new android.widget.FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, barH);
            barLp.topMargin = statusH;
            wrapper.addView(mActionBar.getBarView(), barLp);
            lp.topMargin = contentMt + statusH + barH;
            lp.bottomMargin = contentMb + navH;
            wrapper.addView(content, lp);
            if (statusH > 0) {
                View statusBackdrop = new View(activity);
                int color = getStatusBarColor();
                statusBackdrop.setBackgroundColor(color != 0 ? color : 0xFF000000);
                android.widget.FrameLayout.LayoutParams slp =
                        new android.widget.FrameLayout.LayoutParams(
                                ViewGroup.LayoutParams.MATCH_PARENT, statusH);
                wrapper.addView(statusBackdrop, slp);
            }
            if (navH > 0) {
                View navBackdrop = new View(activity);
                int color = getNavigationBarColor();
                navBackdrop.setBackgroundColor(color != 0 ? color : 0xFF000000);
                android.widget.FrameLayout.LayoutParams nlp =
                        new android.widget.FrameLayout.LayoutParams(
                                ViewGroup.LayoutParams.MATCH_PARENT, navH);
                nlp.gravity = Gravity.BOTTOM;
                wrapper.addView(navBackdrop, nlp);
            }
        }
        mActionBarRoot = wrapper;
        // AOSP：框架 ActionBar 由 PhoneWindow Decor 安装，不回调 Activity.setContentView
        // （AppCompat Activity 的 setContentView 是 delegate 动态覆盖，会重新挂载并成环）。
        if (parent != null) {
            android.widget.FrameLayout.LayoutParams wlp = new android.widget.FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
            parent.addView(wrapper, wlp);
        }
        activity.mContentView = wrapper;
        final int decorConsumeTop = statusH;
        final int decorConsumeBottom = edgeToEdge ? 0 : navH;
        wrapper.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
            @Override
            public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
                if (insets == null) return null;
                return insets.inset(0, decorConsumeTop, 0, decorConsumeBottom);
            }
        });
        if (edgeToEdge) {
            // AOSP edge-to-edge：ActionBar 占位已消费顶部 insets，内容根仍需
            // 通过 fitsSystemWindows 消费底部/侧边系统栏 insets。
            dispatchContentInsets(content, 0, 0, 0, navH);
        }
    }

    /** ActionBar Home 点击：按 AOSP 走 onMenuItemSelected(OPTIONS_PANEL, home)。 */
    public boolean dispatchActionBarHome() {
        if (!(mCallback instanceof android.app.Activity)) return false;
        android.app.Activity activity = (android.app.Activity) mCallback;
        android.view.MenuItem item = new android.app.ActionBarHomeItem();
        return activity.onMenuItemSelected(FEATURE_OPTIONS_PANEL, item);
    }

    /**
     * AOSP Window.isActive()：窗口是否已显示并拥有视图树/表面。
     * VM 单窗口桥接面以内容树或 decor 是否已挂载为判据。
     */
    public boolean isActive() {
        return mContentView != null || mDecor != null;
    }

    public View getDecorView() {
        if (mContentView != null) return mContentView;
        if (mDecor == null) mDecor = new android.widget.FrameLayout(mContext);
        return mDecor;
    }

    public View peekDecorView() {
        return mContentView != null ? mContentView : mDecor;
    }

    public void setContentView(View view) {
        this.mContentView = view;
    }

    public void setContentView(View view, ViewGroup.LayoutParams params) {
        setContentView(view);
    }

    public void setContentView(int layoutResID) {
        View view = LayoutInflater.from(getContext()).inflate(layoutResID, null);
        if (view != null) setContentView(view);
    }

    public void addContentView(View view, ViewGroup.LayoutParams params) {
        if (mContentView instanceof ViewGroup) {
            ((ViewGroup) mContentView).addView(view, params);
        } else if (mContentView == null) {
            mContentView = view;
        }
    }

    public void setBackgroundDrawable(Drawable d) {
        this.mBackgroundDrawable = d;
    }

    public Drawable getBackgroundDrawableForVm() {
        return mBackgroundDrawable;
    }

    public View getContentViewForVm() {
        return mContentView;
    }

    public int getLayoutWidthForVm() {
        // AOSP：WindowManager.LayoutParams 是窗口尺寸/位置的唯一来源；
        // 应用常通过 getAttributes().width=... / setAttributes() 调整窗口
        // （如底部菜单在 onStart 里设 width/height=MATCH_PARENT、gravity=BOTTOM），
        // 必须与 getAttributes() 同步，否则 Dialog 登记仍用旧的 WRAP_CONTENT。
        return mAttributes != null ? mAttributes.width : mLayoutWidth;
    }

    public int getLayoutHeightForVm() {
        return mAttributes != null ? mAttributes.height : mLayoutHeight;
    }

    public int getLayoutGravityForVm() {
        return mAttributes != null ? mAttributes.gravity : mLayoutGravity;
    }

    /** AOSP：dim 浓度归 LayoutParams 所有，get/set 都读写同一个字段。 */
    public float getDimAmount() {
        return getAttributes().dimAmount;
    }

    public void setDimAmount(float amount) {
        getAttributes().dimAmount = amount;
        dispatchWindowAttributesChanged();
    }

    public void setDecorFitsSystemWindows(boolean decorFitsSystemWindows) {
    }

    public boolean isDecorFitsSystemWindows() {
        return true;
    }

    public void setSharedElementsUseOverlay(boolean sharedElementsUseOverlay) {
    }

    public boolean getSharedElementsUseOverlay() {
        return true;
    }

    // ---- 窗口过渡（AOSP Window 公开面；VM 无真实窗口过渡，仅保存配置）----
    private android.transition.Transition mEnterTransition;
    private android.transition.Transition mExitTransition;
    private android.transition.Transition mReturnTransition;
    private android.transition.Transition mReenterTransition;
    private android.transition.Transition mSharedElementEnterTransition;
    private android.transition.Transition mSharedElementExitTransition;
    private android.transition.Transition mSharedElementReturnTransition;
    private android.transition.Transition mSharedElementReenterTransition;

    public void setEnterTransition(android.transition.Transition transition) {
        mEnterTransition = transition;
    }

    public android.transition.Transition getEnterTransition() {
        return mEnterTransition;
    }

    public void setExitTransition(android.transition.Transition transition) {
        mExitTransition = transition;
    }

    public android.transition.Transition getExitTransition() {
        return mExitTransition;
    }

    public void setReturnTransition(android.transition.Transition transition) {
        mReturnTransition = transition;
    }

    public android.transition.Transition getReturnTransition() {
        return mReturnTransition;
    }

    public void setReenterTransition(android.transition.Transition transition) {
        mReenterTransition = transition;
    }

    public android.transition.Transition getReenterTransition() {
        return mReenterTransition;
    }

    public void setSharedElementEnterTransition(android.transition.Transition transition) {
        mSharedElementEnterTransition = transition;
    }

    public android.transition.Transition getSharedElementEnterTransition() {
        return mSharedElementEnterTransition;
    }

    public void setSharedElementExitTransition(android.transition.Transition transition) {
        mSharedElementExitTransition = transition;
    }

    public android.transition.Transition getSharedElementExitTransition() {
        return mSharedElementExitTransition;
    }

    public void setSharedElementReturnTransition(android.transition.Transition transition) {
        mSharedElementReturnTransition = transition;
    }

    public android.transition.Transition getSharedElementReturnTransition() {
        return mSharedElementReturnTransition;
    }

    public void setSharedElementReenterTransition(android.transition.Transition transition) {
        mSharedElementReenterTransition = transition;
    }

    public android.transition.Transition getSharedElementReenterTransition() {
        return mSharedElementReenterTransition;
    }

    public void setStatusBarContrastEnforced(boolean enforce) {
    }

    public void setNavigationBarDividerColor(int color) {
    }

    public void setNavigationBarContrastEnforced(boolean enforce) {
    }

    public void setSoftInputMode(int mode) {
        getAttributes().softInputMode = mode;
        dispatchWindowAttributesChanged();
    }

    public void setGravity(int gravity) {
        this.mLayoutGravity = gravity;
        getAttributes().gravity = gravity;
        dispatchWindowAttributesChanged();
    }

    public void setLayout(int width, int height) {
        this.mLayoutWidth = width;
        this.mLayoutHeight = height;
        WindowManager.LayoutParams attrs = getAttributes();
        attrs.width = width;
        attrs.height = height;
        dispatchWindowAttributesChanged();
    }

    public void setWindowAnimations(int resId) {
        getAttributes().windowAnimations = resId;
    }

    public View findViewById(int id) {
        View decor = peekDecorView();
        return decor != null ? decor.findViewById(id) : null;
    }

    @SuppressWarnings("unchecked")
    public final <T extends View> T requireViewById(int id) {
        T view = (T) findViewById(id);
        if (view == null) {
            throw new IllegalArgumentException("ID does not reference a View inside this Window");
        }
        return view;
    }

    private WindowManager.LayoutParams mAttributes;

    public void setAttributes(WindowManager.LayoutParams a) {
        this.mAttributes = a;
        if (a != null) {
            this.mLayoutWidth = a.width;
            this.mLayoutHeight = a.height;
            this.mLayoutGravity = a.gravity;
        }
        dispatchWindowAttributesChanged();
    }

    private void dispatchWindowAttributesChanged() {
        // AOSP：窗口已 attach 时 setAttributes/setLayout 等会走
        // WindowManager.updateViewLayout；这里通知 VM 窗口登记按新 LayoutParams 重排。
        VmHostWindowInsets.windowFlags(getAttributes().flags);
        android.app.VmHostDialog.updateWindow(this, getLayoutWidthForVm(),
                getLayoutHeightForVm(), getLayoutGravityForVm(), getDimAmount());
        if (mCallback != null) mCallback.onWindowAttributesChanged(getAttributes());
    }

    public WindowManager.LayoutParams getAttributes() {
        // AOSP：窗口恒有 LayoutParams（attach 时创建）；首个取用懒建。
        if (this.mAttributes == null) {
            this.mAttributes = new WindowManager.LayoutParams();
        }
        return this.mAttributes;
    }

    public void takeSurface(SurfaceHolder.Callback2 callback) {
    }

    /** SurfaceHolder 最小面（AOSP android.view.SurfaceHolder 内嵌 Callback2）。 */
    public interface SurfaceHolder {
        interface Callback {
            void surfaceCreated(SurfaceHolder holder);

            void surfaceChanged(SurfaceHolder holder, int format, int width, int height);

            void surfaceDestroyed(SurfaceHolder holder);
        }

        interface Callback2 extends Callback {
            void surfaceRedrawNeeded(SurfaceHolder holder);
        }
    }

    /**
     * AOSP Window.OnFrameMetricsAvailableListener（Sentry FrameMetricsAggregator
     * 链接面；VM 无逐帧指标源，回调不会发生）。
     */
    public interface OnFrameMetricsAvailableListener {
        void onFrameMetricsAvailable(Window window, FrameMetrics frameMetrics,
                                     int dropCountSinceLastInvocation);
    }
}
