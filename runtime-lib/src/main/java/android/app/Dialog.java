package android.app;

import android.content.Context;
import android.content.DialogInterface;
import android.view.View;
import android.view.Window;

/**
 * Guest 侧 android.app.Dialog（lib owner）。
 *
 * <p>此前 lib 里根本没有这个类：guest 的 {@code new Dialog(...)} 直接抛
 * {@code NoClassDefFoundError: android.app.Dialog}（实测日志
 * {@code DexVmFindMiss ... app=-1 boot=-1}，调用点在
 * {@code MainActivity.showGuestDialog}），于是 Dialogs 段的按钮点了没有任何反应。
 *
 * <p>窗口本体仍归桥接层：这里只保存内容树与窗口布局意图，{@link #show()} 经
 * {@link VmHostDialog} 让 VM 把内容树登记为独立窗口根，宿主再按 kPropWindowDim
 * 加遮罩并叠加绘制；{@link #dismiss()} 摘除。
 */
public class Dialog implements DialogInterface {

    private final Context mContext;
    private final Window mWindow;
    private boolean mShowing;
    private boolean mCancelable = true;
    private boolean mCanceledOnTouchOutside = true;
    private OnCancelListener mOnCancelListener;
    private OnDismissListener mOnDismissListener;
    private OnShowListener mOnShowListener;

    public Dialog(Context context) {
        this(context, 0);
    }

    public Dialog(Context context, int themeResId) {
        mContext = context;
        mWindow = new Window(context);
    }

    public final Context getContext() {
        return mContext;
    }

    public Window getWindow() {
        return mWindow;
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

    public void addContentView(View view, android.view.ViewGroup.LayoutParams params) {
        mWindow.addContentView(view, params);
    }

    public View findViewById(int id) {
        return mWindow.findViewById(id);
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

    public void show() {
        if (mShowing) return;
        final View content = mWindow.getContentViewForVm();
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
}
