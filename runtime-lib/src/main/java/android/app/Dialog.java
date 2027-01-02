package android.app;

import android.content.Context;
import android.content.DialogInterface;
import android.os.Bundle;
import android.view.ActionMode;
import android.view.KeyEvent;
import android.view.LayoutInflater;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityEvent;

/**
 * Guest 侧 android.app.Dialog（lib owner）。
 *
 * <p>窗口本体仍归桥接层：这里只保存内容树与窗口布局意图，{@link #show()} 经
 * {@link VmHostDialog} 让 VM 把内容树登记为独立窗口根，宿主再按 kPropWindowDim
 * 加遮罩并叠加绘制；{@link #dismiss()} 摘除。
 *
 * <p>AOSP 语义要点（缺一即与真实 Android 行为分叉）：
 * <ul>
 *   <li>{@code Dialog implements Window.Callback}，且构造时 {@code mWindow.setCallback(this)}——
 *       AppCompatDelegateImpl 构造期会 {@code window.getCallback()} 并断言非空
 *       （{@code "Window callback may not be null"}），缺失则所有 AppCompatDialog
 *       在构造阶段直接失败、弹框永远不出现。</li>
 *   <li>{@code show()} 先派发 {@code onCreate/onStart}，{@code dismiss()} 派发 {@code onStop}，
 *       子类（AppCompatDialog 等）依赖这些钩子完成 delegate 的 install/applyDayNight。</li>
 * </ul>
 */
public class Dialog implements DialogInterface, Window.Callback {

    private final Context mContext;
    private final Window mWindow;
    private boolean mShowing;
    private boolean mCreated;
    private boolean mCancelable = true;
    private boolean mCanceledOnTouchOutside = true;
    private Activity mOwnerActivity;
    private OnCancelListener mOnCancelListener;
    private OnDismissListener mOnDismissListener;
    private OnShowListener mOnShowListener;
    private OnKeyListener mOnKeyListener;
    // AOSP AudioManager.USE_DEFAULT_STREAM_TYPE（本 lib 的 AudioManager 未声明该常量）。
    private int mVolumeControlStream = -2147483648;

    public Dialog(Context context) {
        this(context, 0);
    }

    public Dialog(Context context, int themeResId) {
        mContext = context;
        mWindow = new Window(context);
        // AOSP Dialog：窗口回调就是 Dialog 自身。
        mWindow.setCallback(this);
    }

    public Dialog(Context context, boolean cancelable, OnCancelListener cancelListener) {
        this(context, 0);
        mCancelable = cancelable;
        mOnCancelListener = cancelListener;
    }

    public final Context getContext() {
        return mContext;
    }

    private android.window.OnBackInvokedDispatcher mBackInvokedDispatcher;

    /** AOSP API 33+：Dialog.getOnBackInvokedDispatcher 恒非空（预测返回分发器）。 */
    public android.window.OnBackInvokedDispatcher getOnBackInvokedDispatcher() {
        if (mBackInvokedDispatcher == null) {
            mBackInvokedDispatcher = new android.window.WindowOnBackInvokedDispatcher();
        }
        return mBackInvokedDispatcher;
    }

    public Window getWindow() {
        return mWindow;
    }

    public LayoutInflater getLayoutInflater() {
        return LayoutInflater.from(mContext);
    }

    public void setOwnerActivity(Activity owner) {
        mOwnerActivity = owner;
    }

    public final Activity getOwnerActivity() {
        return mOwnerActivity;
    }

    public boolean requestWindowFeature(int featureId) {
        mWindow.requestFeature(featureId);
        return true;
    }

    public void setTitle(CharSequence title) {
        mWindow.setTitle(title);
    }

    public void setTitle(int titleId) {
        CharSequence resolved = null;
        if (mContext != null && mContext.getResources() != null) {
            try {
                resolved = mContext.getResources().getString(titleId);
            } catch (RuntimeException ignored) {
                resolved = null;
            }
        }
        if (resolved != null) mWindow.setTitle(resolved);
    }

    public void setContentView(View view) {
        mWindow.setContentView(view);
    }

    public void setContentView(int layoutResID) {
        mWindow.setContentView(layoutResID);
    }

    public void addContentView(View view, ViewGroup.LayoutParams params) {
        mWindow.addContentView(view, params);
    }

    public View findViewById(int id) {
        return mWindow.findViewById(id);
    }

    @SuppressWarnings("unchecked")
    public final <T extends View> T requireViewById(int id) {
        T view = (T) findViewById(id);
        if (view == null) {
            throw new IllegalArgumentException("ID does not reference a View inside this Dialog");
        }
        return view;
    }

    public boolean isShowing() {
        return mShowing;
    }

    public void setCancelable(boolean flag) {
        mCancelable = flag;
    }

    public void setCanceledOnTouchOutside(boolean cancel) {
        mCanceledOnTouchOutside = cancel;
    }

    public boolean isCanceledOnTouchOutside() {
        return mCanceledOnTouchOutside;
    }

    public void setOnCancelListener(OnCancelListener listener) {
        mOnCancelListener = listener;
    }

    public void setOnDismissListener(OnDismissListener listener) {
        mOnDismissListener = listener;
    }

    public void setOnShowListener(OnShowListener listener) {
        mOnShowListener = listener;
    }

    public void setOnKeyListener(OnKeyListener listener) {
        mOnKeyListener = listener;
    }

    public void setVolumeControlStream(int streamType) {
        mVolumeControlStream = streamType;
    }

    public int getVolumeControlStream() {
        return mVolumeControlStream;
    }

    public void takeKeyEvents(boolean get) {
    }

    public void setFeatureDrawable(int featureId, android.graphics.drawable.Drawable drawable) {
        mWindow.setChildDrawable(featureId, drawable);
    }

    public void setFeatureDrawableResource(int featureId, int resId) {
        // 本 lib 的 Resources 无 getDrawable(int) 面：feature 装饰在 VM 侧本就是
        // no-op（Window.setChildDrawable 空实现），这里只保留调用形态。
        mWindow.setChildDrawable(featureId, null);
    }

    public void setFeatureInt(int featureId, int value) {
        mWindow.setChildInt(featureId, value);
    }

    // ---- 生命周期（AOSP Dialog 的 dispatchOnCreate/onStart/onStop 钩子面）----

    protected void onCreate(Bundle savedInstanceState) {
    }

    protected void onStart() {
    }

    protected void onStop() {
    }

    protected void onSaveInstanceState(Bundle outState) {
    }

    public Bundle onSaveInstanceState() {
        Bundle out = new Bundle();
        onSaveInstanceState(out);
        return out;
    }

    public void onRestoreInstanceState(Bundle savedInstanceState) {
    }

    public void show() {
        if (mShowing) return;
        // AOSP 顺序：先 dispatchOnCreate/onStart，内容树由子类的 onCreate 建立
        // （AppCompatDialog 等都在 onCreate 里 setContentView）。顺序颠倒会让
        // 「内容树为空」误判，弹框永远登记不出窗口。
        if (!mCreated) {
            mCreated = true;
            onCreate(null);
        }
        onStart();
        // 保留既有约定：确实没有内容树就不登记空窗（避免凭空多出一层遮罩）。
        if (mWindow.peekDecorView() == null) return;
        // AOSP Dialog.show 把 Window 的 decor 整棵树挂到窗口：decor 包含
        // android.R.id.content 容器与内容树，attach/Handler/Lifecycle 沿整树
        // 生效（只 attach 内容子视图会让提前通过 getDecorView 物化的 decor
        // 处于未附着状态，Compose WindowRecomposer 取 Handler 时为 null）。
        final View content = mWindow.getDecorView();
        if (content == null) return;
        VmHostDialog.show(this, content, mWindow.getLayoutWidthForVm(),
                mWindow.getLayoutHeightForVm(), mWindow.getLayoutGravityForVm(),
                mWindow.getDimAmount(), mCancelable);
        mShowing = true;
        if (mOnShowListener != null) mOnShowListener.onShow(this);
    }

    public void hide() {
        if (!mShowing) return;
        VmHostDialog.dismiss(this);
        mShowing = false;
    }

    @Override
    public void dismiss() {
        if (!mShowing) return;
        VmHostDialog.dismiss(this);
        mShowing = false;
        onStop();
        if (mOnDismissListener != null) mOnDismissListener.onDismiss(this);
    }

    @Override
    public void cancel() {
        if (mOnCancelListener != null) mOnCancelListener.onCancel(this);
        dismiss();
    }

    public void onBackPressed() {
        if (mCancelable) cancel();
    }

    // ---- 按键/触摸派发（AOSP Dialog 语义）----

    public boolean onKeyDown(int keyCode, KeyEvent event) {
        // AOSP：BACK 先 startTracking，抬起时才触发 onBackPressed；
        // 本 VM 无按键跟踪状态，抬起侧统一处理，这里只消费避免穿透。
        return keyCode == KeyEvent.KEYCODE_BACK;
    }

    public boolean onKeyUp(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_BACK) {
            onBackPressed();
            return true;
        }
        return false;
    }

    public boolean onKeyLongPress(int keyCode, KeyEvent event) {
        return false;
    }

    public boolean onTouchEvent(MotionEvent event) {
        return false;
    }

    public boolean onTrackballEvent(MotionEvent event) {
        return false;
    }

    public boolean onGenericMotionEvent(MotionEvent event) {
        return false;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event == null) return false;
        if (mOnKeyListener != null
                && mOnKeyListener.onKey(this, event.getKeyCode(), event)) {
            return true;
        }
        switch (event.getAction()) {
            case KeyEvent.ACTION_DOWN:
                return onKeyDown(event.getKeyCode(), event);
            case KeyEvent.ACTION_UP:
                return onKeyUp(event.getKeyCode(), event);
            default:
                return false;
        }
    }

    @Override
    public boolean dispatchKeyShortcutEvent(KeyEvent event) {
        return false;
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        return onTouchEvent(event);
    }

    @Override
    public boolean dispatchTrackballEvent(MotionEvent event) {
        return onTrackballEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        return onGenericMotionEvent(event);
    }

    @Override
    public boolean dispatchPopulateAccessibilityEvent(AccessibilityEvent event) {
        return false;
    }

    // ---- 菜单/面板面（Window.Callback 必实现；AOSP 默认不创建任何面板）----

    @Override
    public View onCreatePanelView(int featureId) {
        return null;
    }

    @Override
    public boolean onCreatePanelMenu(int featureId, Menu menu) {
        return false;
    }

    @Override
    public boolean onPreparePanel(int featureId, View view, Menu menu) {
        return true;
    }

    @Override
    public boolean onMenuOpened(int featureId, Menu menu) {
        return true;
    }

    @Override
    public boolean onMenuItemSelected(int featureId, MenuItem item) {
        return false;
    }

    public void onPanelClosed(int featureId, Menu menu) {
    }

    public boolean onCreateOptionsMenu(Menu menu) {
        return false;
    }

    public boolean onPrepareOptionsMenu(Menu menu) {
        return true;
    }

    public boolean onOptionsItemSelected(MenuItem item) {
        return false;
    }

    public void onOptionsMenuClosed(Menu menu) {
    }

    // ---- 窗口状态面（Window.Callback）----

    @Override
    public void onWindowAttributesChanged(WindowManager.LayoutParams attrs) {
        // AOSP Dialog.onWindowAttributesChanged 为空实现：窗口参数更新由
        // Window 侧（updateViewLayout 语义）完成，见 Window.dispatchWindowAttributesChanged。
    }

    @Override
    public void onContentChanged() {
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
    }

    @Override
    public void onAttachedToWindow() {
    }

    @Override
    public void onDetachedFromWindow() {
    }

    @Override
    public boolean onSearchRequested() {
        return false;
    }

    @Override
    public boolean onSearchRequested(AccessibilityEvent searchEvent) {
        return onSearchRequested();
    }

    @Override
    public ActionMode onWindowStartingActionMode(ActionMode.Callback callback) {
        return null;
    }

    @Override
    public void onActionModeStarted(ActionMode mode) {
    }

    @Override
    public void onActionModeFinished(ActionMode mode) {
    }
}
