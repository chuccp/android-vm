package android.content;

/**
 * Guest 侧 android.content.DialogInterface（lib owner）。
 *
 * <p>只保留 Dialog 需要的回调面与按钮常量；真实弹窗由 VM 登记窗口、
 * 宿主 UI 桥叠加出画。
 */
public interface DialogInterface {

    int BUTTON_POSITIVE = -1;
    int BUTTON_NEGATIVE = -2;
    int BUTTON_NEUTRAL = -3;

    int BUTTON1 = BUTTON_POSITIVE;
    int BUTTON2 = BUTTON_NEGATIVE;
    int BUTTON3 = BUTTON_NEUTRAL;

    void cancel();

    void dismiss();

    interface OnClickListener {
        void onClick(DialogInterface dialog, int which);
    }

    interface OnMultiChoiceClickListener {
        void onClick(DialogInterface dialog, int which, boolean isChecked);
    }

    interface OnCancelListener {
        void onCancel(DialogInterface dialog);
    }

    interface OnDismissListener {
        void onDismiss(DialogInterface dialog);
    }

    interface OnShowListener {
        void onShow(DialogInterface dialog);
    }

    interface OnKeyListener {
        boolean onKey(DialogInterface dialog, int keyCode, android.view.KeyEvent event);
    }
}
