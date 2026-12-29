package android.widget;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.view.View;
import android.view.ViewGroup;

/**
 * Guest 侧 android.widget.PopupWindow（lib owner）。
 *
 * <p>此前 lib 里没有这个类：guest 调 {@code new PopupWindow(view)} 直接抛
 * {@code NoClassDefFoundError: Landroid/widget/PopupWindow;}（实测日志
 * {@code NestVmTouch: dispatch failed … ClassNotFoundException: android.widget.PopupWindow}），
 * Dialogs 段的 SHOW POPUPWINDOW 点了没有任何反应。
 *
 * <p>浮层本体归宿主：这里只保存内容树与位置/尺寸意图，{@link #showAtLocation}
 * 经 {@link VmHostPopupWindow} 让 VM 登记浮层窗口根，宿主负责物化与关闭回灌。
 */
public class PopupWindow {

    private View mContentView;
    private int mWidth = ViewGroup.LayoutParams.WRAP_CONTENT;
    private int mHeight = ViewGroup.LayoutParams.WRAP_CONTENT;
    private boolean mShowing;
    private boolean mFocusable;
    private boolean mOutsideTouchable;
    private Drawable mBackground;
    private OnDismissListener mOnDismissListener;

    /** AOSP 同形：浮层关闭回调。 */
    public interface OnDismissListener {
        void onDismiss();
    }

    public PopupWindow() {
    }

    /** AOSP 公开签名：PopupWindow(Context)。 */
    public PopupWindow(Context context) {
    }

    /** AOSP 公开签名：PopupWindow(Context, AttributeSet)。 */
    public PopupWindow(Context context, android.util.AttributeSet attrs) {
    }

    public PopupWindow(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
    }

    public PopupWindow(Context context, android.util.AttributeSet attrs, int defStyleAttr,
                       int defStyleRes) {
    }

    public PopupWindow(View contentView) {
        mContentView = contentView;
    }

    public PopupWindow(int width, int height) {
        mWidth = width;
        mHeight = height;
    }

    public PopupWindow(View contentView, int width, int height) {
        mContentView = contentView;
        mWidth = width;
        mHeight = height;
    }

    public PopupWindow(View contentView, int width, int height, boolean focusable) {
        mContentView = contentView;
        mWidth = width;
        mHeight = height;
        mFocusable = focusable;
    }

    private boolean mTouchable = true;
    private boolean mClippingEnabled = true;
    private boolean mTouchModal = true;
    private boolean mOverlapAnchor;
    private int mAnimationStyle = -1;
    private int mInputMethodMode;
    private int mSoftInputMode;
    private int mWindowLayoutType;
    private View.OnTouchListener mTouchInterceptor;

    public void setTouchable(boolean touchable) {
        mTouchable = touchable;
    }

    public boolean isTouchable() {
        return mTouchable;
    }

    public void setClippingEnabled(boolean enabled) {
        mClippingEnabled = enabled;
    }

    public boolean isClippingEnabled() {
        return mClippingEnabled;
    }

    public void setTouchModal(boolean touchModal) {
        mTouchModal = touchModal;
    }

    public boolean isTouchModal() {
        return mTouchModal;
    }

    public void setElevation(float elevation) {
    }

    public void setTouchInterceptor(View.OnTouchListener listener) {
        mTouchInterceptor = listener;
    }

    public void setWindowLayoutMode(int widthSpec, int heightSpec) {
    }

    public void setAnimationStyle(int animationStyle) {
        mAnimationStyle = animationStyle;
    }

    public int getAnimationStyle() {
        return mAnimationStyle;
    }

    public void setInputMethodMode(int mode) {
        mInputMethodMode = mode;
    }

    public int getInputMethodMode() {
        return mInputMethodMode;
    }

    public void setSoftInputMode(int mode) {
        mSoftInputMode = mode;
    }

    public int getSoftInputMode() {
        return mSoftInputMode;
    }

    public void setOverlapAnchor(boolean overlapAnchor) {
        mOverlapAnchor = overlapAnchor;
    }

    public boolean getOverlapAnchor() {
        return mOverlapAnchor;
    }

    public boolean isAboveAnchor() {
        return false;
    }

    public void setEpicenterBounds(android.graphics.Rect bounds) {
    }

    public void setEnterTransition(android.transition.Transition transition) {
    }

    public void setExitTransition(android.transition.Transition transition) {
    }

    public void setIsClippedToScreen(boolean isClippedToScreen) {
    }

    public void setWindowLayoutType(int layoutType) {
        mWindowLayoutType = layoutType;
    }

    public int getWindowLayoutType() {
        return mWindowLayoutType;
    }

    public int getMaxAvailableHeight(View anchor) {
        return getMaxAvailableHeight(anchor, 0);
    }

    public int getMaxAvailableHeight(View anchor, int yOffset) {
        return 1920;
    }

    public int getMaxAvailableHeight(View anchor, int yOffset, boolean ignoreGravity) {
        return 1920;
    }

    public void setContentView(View contentView) {
        mContentView = contentView;
    }

    public View getContentView() {
        return mContentView;
    }

    public void setWidth(int width) {
        mWidth = width;
    }

    public int getWidth() {
        return mWidth;
    }

    public void setHeight(int height) {
        mHeight = height;
    }

    public int getHeight() {
        return mHeight;
    }

    public void setFocusable(boolean focusable) {
        mFocusable = focusable;
    }

    public boolean isFocusable() {
        return mFocusable;
    }

    public void setOutsideTouchable(boolean touchable) {
        mOutsideTouchable = touchable;
    }

    public boolean isOutsideTouchable() {
        return mOutsideTouchable;
    }

    public void setBackgroundDrawable(Drawable background) {
        mBackground = background;
    }

    public Drawable getBackground() {
        return mBackground;
    }

    public void setOnDismissListener(OnDismissListener listener) {
        mOnDismissListener = listener;
    }

    public boolean isShowing() {
        return mShowing;
    }

    public void showAtLocation(View parent, int gravity, int x, int y) {
        if (mContentView == null || mShowing) return;
        VmHostPopupWindow.showWindow(this, mContentView, x, y, mWidth, mHeight);
        mShowing = true;
    }

    public void showAsDropDown(View anchor) {
        showAsDropDown(anchor, 0, 0);
    }

    /**
     * AOSP 同形的下拉定位：浮层贴在锚点下方、左缘对齐锚点，再叠加 xoff/yoff。
     *
     * <p>此前这里直接把 xoff/yoff 当绝对坐标交给宿主（{@code showAtLocation(anchor,
     * 0, xoff, yoff)}），锚点位置完全丢失：实测 {@code showAsDropDown(anchor, 0, 8)}
     * 的浮层落在屏幕左上角 (0,8)，压住工具栏，而不是贴在按钮下方。这里按锚点的
     * 绝对坐标换算成浮层落点。
     */
    public void showAsDropDown(View anchor, int xoff, int yoff) {
        if (anchor == null) {
            showAtLocation(null, 0, xoff, yoff);
            return;
        }
        if (mContentView == null || mShowing) return;
        final int[] location = new int[2];
        anchor.getLocationOnScreen(location);
        showAtLocation(anchor, 0, location[0] + xoff,
                location[1] + anchor.getHeight() + yoff);
    }

    public void showAsDropDown(View anchor, int xoff, int yoff, int gravity) {
        showAsDropDown(anchor, xoff, yoff);
    }

    public void update(View anchor, int width, int height, int xoff, int yoff) {
        if (mWidth != width || mHeight != height) {
            mWidth = width;
            mHeight = height;
        }
        if (mShowing) showAsDropDown(anchor, xoff, yoff);
    }

    public void update(int x, int y, int width, int height) {
        mWidth = width;
        mHeight = height;
    }

    public void update(View anchor, int width, int height) {
        update(anchor, width, height, 0, 0);
    }

    public void dismiss() {
        if (!mShowing) return;
        VmHostPopupWindow.dismissWindow(this);
        mShowing = false;
        if (mOnDismissListener != null) mOnDismissListener.onDismiss();
    }

    /**
     * 宿主回灌入口：宿主侧关闭了浮层（外点关闭，VM 侧
     * InjectGuestObjectPopup kind=1 调用）。
     *
     * <p>缺这个入口时宿主的关闭事件派发不到 guest，浮层被关掉但 guest 仍认为
     * {@link #isShowing()} 为 true。
     */
    public void onHostDismissed() {
        if (!mShowing) return;
        mShowing = false;
        if (mOnDismissListener != null) mOnDismissListener.onDismiss();
    }
}
