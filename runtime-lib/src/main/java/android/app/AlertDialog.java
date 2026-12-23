package android.app;

import android.content.Context;
import android.content.DialogInterface;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Guest 侧 android.app.AlertDialog（lib owner）。
 *
 * <p>此前 lib 里没有这个类及其 Builder：guest 调
 * {@code new AlertDialog.Builder(this)} 直接抛
 * {@code NoClassDefFoundError: android.app.AlertDialog$Builder}（实测日志
 * {@code NestVmFindMiss ... app=-1 boot=-1}，调用点
 * {@code MainActivity.showGuestAlertDialog}），Dialogs 段的
 * SHOW ALERTDIALOG 按钮点了没有任何反应。
 *
 * <p>内容树在这里程序化搭建（标题 / 正文 / 三个按钮），窗口登记沿用
 * {@link Dialog#show()}：内容树作为独立窗口根进入 UI 桥快照，宿主负责遮罩与
 * 卡片底板。
 */
public class AlertDialog extends Dialog {

    private CharSequence mMessage;
    private Button mPositiveButton;
    private Button mNegativeButton;
    private Button mNeutralButton;

    /** AOSP AlertDialog.setMessage：显示/更新正文内容。 */
    public void setMessage(CharSequence message) {
        mMessage = message;
        if (message != null && getContext() != null) {
            LinearLayout root = new LinearLayout(getContext());
            root.setOrientation(LinearLayout.VERTICAL);
            TextView tv = new TextView(getContext());
            tv.setText(message);
            tv.setPadding(48, 48, 48, 48);
            root.addView(tv);
            setContentView(root);
        }
    }

    public void setMessage(int resId) {
        setMessage(getContext() != null ? getContext().getText(resId) : null);
    }

    public Button getButton(int whichButton) {
        switch (whichButton) {
            case DialogInterface.BUTTON_POSITIVE: return mPositiveButton;
            case DialogInterface.BUTTON_NEGATIVE: return mNegativeButton;
            case DialogInterface.BUTTON_NEUTRAL: return mNeutralButton;
            default: return null;
        }
    }

    protected AlertDialog(Context context) {
        super(context);
    }

    protected AlertDialog(Context context, int themeResId) {
        super(context, themeResId);
    }

    /** AOSP 同形：AlertDialog 的链式构造器。 */
    public static class Builder {

        private final Context mContext;
        private CharSequence mTitle;
        private CharSequence mMessage;
        private CharSequence mPositiveText;
        private CharSequence mNegativeText;
        private CharSequence mNeutralText;
        private DialogInterface.OnClickListener mPositiveListener;
        private DialogInterface.OnClickListener mNegativeListener;
        private DialogInterface.OnClickListener mNeutralListener;
        private boolean mCancelable = true;

        public Builder(Context context) {
            mContext = context;
        }

        public Builder setTitle(CharSequence title) {
            mTitle = title;
            return this;
        }

        public Builder setTitle(int titleId) {
            mTitle = resolve(mContext, titleId);
            return this;
        }

        public Builder setMessage(CharSequence message) {
            mMessage = message;
            return this;
        }

        public Builder setMessage(int messageId) {
            mMessage = resolve(mContext, messageId);
            return this;
        }

        public Builder setPositiveButton(CharSequence text,
                                         DialogInterface.OnClickListener listener) {
            mPositiveText = text;
            mPositiveListener = listener;
            return this;
        }

        public Builder setPositiveButton(int textId,
                                         DialogInterface.OnClickListener listener) {
            mPositiveText = resolve(mContext, textId);
            mPositiveListener = listener;
            return this;
        }

        public Builder setNegativeButton(CharSequence text,
                                         DialogInterface.OnClickListener listener) {
            mNegativeText = text;
            mNegativeListener = listener;
            return this;
        }

        public Builder setNegativeButton(int textId,
                                         DialogInterface.OnClickListener listener) {
            mNegativeText = resolve(mContext, textId);
            mNegativeListener = listener;
            return this;
        }

        /** 资源 id → 文案；解析不到时返回 null，交给调用方回退。 */
        private static CharSequence resolve(Context context, int resId) {
            if (context == null || context.getResources() == null) return null;
            try {
                return context.getResources().getString(resId);
            } catch (RuntimeException ignored) {
                return null;
            }
        }

        public Builder setNeutralButton(CharSequence text,
                                        DialogInterface.OnClickListener listener) {
            mNeutralText = text;
            mNeutralListener = listener;
            return this;
        }

        public Builder setCancelable(boolean cancelable) {
            mCancelable = cancelable;
            return this;
        }

        public AlertDialog create() {
            final AlertDialog dialog = new AlertDialog(mContext);
            dialog.setCancelable(mCancelable);
            dialog.setContentView(buildContent(dialog));
            return dialog;
        }

        public AlertDialog show() {
            final AlertDialog dialog = create();
            dialog.show();
            return dialog;
        }

        /** 程序化内容树：竖向容器 + 标题 / 正文 / 按钮行。 */
        private View buildContent(final AlertDialog dialog) {
            final LinearLayout root = new LinearLayout(mContext);
            root.setOrientation(LinearLayout.VERTICAL);
            final float density = mContext == null || mContext.getResources() == null
                    ? 1f : mContext.getResources().getDisplayMetrics().density;
            final int pad = Math.round(24f * density);
            root.setPadding(pad, pad, pad, pad);

            if (mTitle != null && mTitle.length() > 0) {
                TextView title = new TextView(mContext);
                title.setText(mTitle);
                title.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 20f);
                title.setTextColor(0xFF161B26);
                title.setPadding(0, 0, 0, Math.round(8f * density));
                root.addView(title);
            }
            if (mMessage != null && mMessage.length() > 0) {
                TextView message = new TextView(mContext);
                message.setText(mMessage);
                message.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 16f);
                message.setTextColor(0xFF3C4453);
                message.setPadding(0, 0, 0, Math.round(12f * density));
                root.addView(message);
            }
            addButton(root, dialog, mNegativeText, mNegativeListener, density);
            addButton(root, dialog, mNeutralText, mNeutralListener, density);
            addButton(root, dialog, mPositiveText, mPositiveListener, density);
            return root;
        }

        private void addButton(LinearLayout root, final AlertDialog dialog, CharSequence text,
                               final DialogInterface.OnClickListener listener, float density) {
            if (text == null || text.length() == 0) {
                if (text == null && listener == null) return;
                if (text == null) text = "OK";
            }
            Button button = new Button(mContext);
            if (listener == mPositiveListener && text == mPositiveText) dialog.mPositiveButton = button;
            else if (listener == mNegativeListener && text == mNegativeText) dialog.mNegativeButton = button;
            else if (listener == mNeutralListener && text == mNeutralText) dialog.mNeutralButton = button;
            button.setText(text);
            button.setPadding(0, Math.round(12f * density), 0, 0);
            if (listener != null) {
                final CharSequence finalText = text;
                button.setOnClickListener(new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        listener.onClick(dialog, DialogInterface.BUTTON_POSITIVE);
                        dialog.dismiss();
                    }
                });
            }
            root.addView(button);
        }
    }
}
