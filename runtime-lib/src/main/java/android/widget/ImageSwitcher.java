package android.widget;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.util.AttributeSet;
import android.view.View;

/**
 * Guest 侧 android.widget.ImageSwitcher（AOSP 语义）。
 *
 * <p>对 {@link #getNextView()} 返回的 ImageView 设置图像后调用 {@link #showNext()}
 * 切换到该视图。
 */
public class ImageSwitcher extends ViewSwitcher {

    public ImageSwitcher(Context context) {
        super(context);
    }

    public ImageSwitcher(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ImageSwitcher(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ImageSwitcher(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public void setImageResource(int resId) {
        View next = getNextView();
        if (next instanceof ImageView) ((ImageView) next).setImageResource(resId);
        showNext();
    }

    public void setImageDrawable(Drawable drawable) {
        View next = getNextView();
        if (next instanceof ImageView) ((ImageView) next).setImageDrawable(drawable);
        showNext();
    }

    public void setImageURI(Uri uri) {
        View next = getNextView();
        if (next instanceof ImageView) ((ImageView) next).setImageURI(uri);
        showNext();
    }

    @Override
    public CharSequence getAccessibilityClassName() {
        return ImageSwitcher.class.getName();
    }
}
