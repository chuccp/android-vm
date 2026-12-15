package android.widget;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.View;

/**
 * Guest 侧 android.widget.ImageView（lib owner）。
 *
 * <p>只维护图像相关状态（drawable / imageAlpha / scaleType）。显示面与位图
 * 编解码由宿主侧能力承接；View 的选中、背景、可见性等语义沿用父类。
 */
public class ImageView extends View {

    /** AOSP 同形：缩放方式。 */
    public enum ScaleType {
        MATRIX,
        FIT_XY,
        FIT_START,
        FIT_CENTER,
        FIT_END,
        CENTER,
        CENTER_CROP,
        CENTER_INSIDE
    }

    private Drawable mDrawable;
    private int mImageResource;
    private int mImageAlpha = 255;
    private ScaleType mScaleType = ScaleType.FIT_CENTER;
    private int mImageTintColor;

    public ImageView(Context context) {
        super(context);
    }

    public ImageView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ImageView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ImageView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    /** AOSP 同形：ImageView 自己的图像 alpha（0..255）。 */
    public void setAlpha(int alpha) {
        mImageAlpha = alpha < 0 ? 0 : (alpha > 255 ? 255 : alpha);
        super.setAlpha(mImageAlpha / 255.0f);
    }

    public int getImageAlpha() {
        return mImageAlpha;
    }

    public void setImageDrawable(Drawable drawable) {
        mImageResource = 0;
        mDrawable = drawable;
        if (drawable != null) {
            drawable.setCallback(null);
            drawable.setBounds(0, 0, getWidth(), getHeight());
        }
        invalidate();
    }

    public Drawable getDrawable() {
        return mDrawable;
    }

    public void setImageResource(int resId) {
        mImageResource = resId;
        // 位图资源由宿主按 resource id 从 guest APK 装载；guest 侧不再做
        // Resources.getDrawable（当前资源面只支持颜色/XML drawable）。
        mDrawable = null;
        invalidate();
    }

    public void setImageBitmap(Bitmap bitmap) {
        if (bitmap == null) {
            setImageDrawable(null);
        } else {
            setImageDrawable(new BitmapDrawable(getResources(), bitmap));
        }
    }

    public void setImageURI(Object uri) {
    }

    public void setScaleType(ScaleType scaleType) {
        if (scaleType != null) mScaleType = scaleType;
    }

    public ScaleType getScaleType() {
        return mScaleType;
    }

    public void setImageTintList(Object tint) {
    }

    public void setImageTintMode(Object mode) {
    }

    public void setColorFilter(int color) {
        mImageTintColor = color;
    }

    public void clearColorFilter() {
        mImageTintColor = 0;
    }

    public boolean hasOverlappingRendering() {
        return false;
    }
}
