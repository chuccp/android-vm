package android.widget;

import android.content.Context;

/** Guest toast state; VmHostToast materializes the host overlay. */
public class Toast {
    public static final int LENGTH_SHORT = 0;
    public static final int LENGTH_LONG = 1;

    private final Context mContext;
    CharSequence mText;
    int mDuration = LENGTH_SHORT;
    private android.view.View mView;

    public Toast(Context context) {
        mContext = context;
    }

    public static Toast makeText(Context context, CharSequence text, int duration) {
        Toast toast = new Toast(context);
        toast.mText = text == null ? "" : text;
        toast.mDuration = duration;
        return toast;
    }

    public static Toast makeText(Context context, int resId, int duration) {
        return makeText(context, context.getText(resId), duration);
    }

    public void setText(CharSequence text) {
        mText = text == null ? "" : text;
    }

    public void setText(int resId) {
        setText(mContext.getText(resId));
    }

    public void setDuration(int duration) {
        mDuration = duration;
    }

    /** Deprecated on modern Android but still used by legacy/custom toast code. */
    public void setView(android.view.View view) {
        mView = view;
    }

    public android.view.View getView() {
        return mView;
    }

    public int getDuration() {
        return mDuration;
    }

    public void show() {
        VmHostToast.show(this);
    }

    public void cancel() {
    }

}
