package android.widget;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.ColorFilter;
import android.graphics.Matrix;
import android.graphics.PorterDuff;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.BitmapDrawable;
import android.net.Uri;
import android.util.AttributeSet;
import android.view.View;

/**
 * 图片视图（AOSP android.widget.ImageView 公开面；§31.7 C 档 lib——图像态字段 +
 * scaleType 面；真光栅化归桥接渲染层）。
 */
public class ImageView extends View {

    /** 缩放类型（AOSP ImageView.ScaleType 枚举）。 */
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
    private Bitmap mBitmap;
    private Matrix mMatrix;
    private ScaleType mScaleType = ScaleType.FIT_CENTER;
    // 字段名与桥接 props 契约对齐（ui_bridge_protocol 读 mImageResource）。
    private int mImageResource;
    private Uri mUri;
    private int mImageAlpha = 255;
    private ColorFilter mColorFilter;
    private boolean mAdjustViewBounds;
    private int mMaxWidth = Integer.MAX_VALUE;
    private int mMaxHeight = Integer.MAX_VALUE;

    public ImageView(Context context) {
        super(context);
    }

    public ImageView(Context context, AttributeSet attrs) {
        this(context);
    }

    public ImageView(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    public void setImageResource(int resId) {
        this.mImageResource = resId;
        this.mDrawable = null;
        this.mBitmap = null;
    }

    public void setImageURI(Uri uri) {
        this.mUri = uri;
        this.mImageResource = 0;
        this.mDrawable = null;
        this.mBitmap = null;
    }

    public void setImageDrawable(Drawable drawable) {
        this.mDrawable = drawable;
        this.mBitmap = drawable instanceof BitmapDrawable
                ? ((BitmapDrawable) drawable).getBitmap() : null;
        applyDrawableEffects();
    }

    /**
     * AOSP ImageView.onMeasure 近似：内容尺寸 = drawable 固有尺寸 + padding，
     * 经 resolveSize 收敛。无 drawable 的 wrap_content 图片收为 0（若不覆写，
     * 会落到 View.onMeasure 的 getDefaultSize——AT_MOST 下直接吃满父约束，
     * 底部导航背景图把导航容器撑成全屏的根因）。
     */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int w = getPaddingLeft() + getPaddingRight();
        int h = getPaddingTop() + getPaddingBottom();
        Drawable d = this.mDrawable;
        int dw = -1;
        int dh = -1;
        if (d != null) {
            dw = d.getIntrinsicWidth();
            dh = d.getIntrinsicHeight();
            if (dw > 0) w += dw;
            if (dh > 0) h += dh;
        }
        if (d != null && mAdjustViewBounds && dw > 0 && dh > 0) {
            int availableWidth = View.MeasureSpec.getSize(widthMeasureSpec);
            int availableHeight = View.MeasureSpec.getSize(heightMeasureSpec);
            if (availableWidth > 0 && availableHeight > 0) {
                float scale = Math.min(
                        availableWidth / (float) (dw + getPaddingLeft() + getPaddingRight()),
                        availableHeight / (float) (dh + getPaddingTop() + getPaddingBottom()));
                if (scale > 0f && scale < 1f) {
                    w = Math.round(w * scale);
                    h = Math.round(h * scale);
                }
            }
        }
        w = Math.min(w, mMaxWidth);
        h = Math.min(h, mMaxHeight);
        setMeasuredDimension(resolveSize(w, widthMeasureSpec),
                resolveSize(h, heightMeasureSpec));
    }

    public void setImageBitmap(Bitmap bm) {
        this.mBitmap = bm;
        this.mDrawable = null;
        applyDrawableEffects();
    }

    public void setImageState(int[] state, boolean merge) {
        if (mDrawable != null) mDrawable.setState(state);
    }

    public void setImageLevel(int level) {
        if (mDrawable != null) mDrawable.setLevel(level);
    }

    public void setBackgroundResource(int resId) {
        super.setBackgroundResource(resId);
    }

    public void setBackground(Drawable background) {
        super.setBackground(background);
    }

    public void setColorFilter(int color) {
        setColorFilter(color, PorterDuff.Mode.SRC_ATOP);
    }

    public void setColorFilter(int color, PorterDuff.Mode mode) {
        this.mColorFilter = new android.graphics.PorterDuffColorFilter(color, mode);
        applyDrawableEffects();
    }

    public void clearColorFilter() {
        this.mColorFilter = null;
        applyDrawableEffects();
    }

    public Drawable getDrawable() {
        return this.mDrawable;
    }

    public void setScaleType(ScaleType scaleType) {
        this.mScaleType = scaleType != null ? scaleType : ScaleType.FIT_CENTER;
    }

    public ScaleType getScaleType() {
        return this.mScaleType;
    }

    public void setAdjustViewBounds(boolean adjustViewBounds) {
        this.mAdjustViewBounds = adjustViewBounds;
    }

    public void setMaxWidth(int maxWidth) {
        if (maxWidth < 0) throw new IllegalArgumentException("maxWidth < 0");
        this.mMaxWidth = maxWidth;
        requestLayout();
    }

    public void setMaxHeight(int maxHeight) {
        if (maxHeight < 0) throw new IllegalArgumentException("maxHeight < 0");
        this.mMaxHeight = maxHeight;
        requestLayout();
    }

    public void setImageMatrix(Matrix matrix) {
        if (matrix == null) throw new NullPointerException("matrix");
        this.mMatrix = new Matrix(matrix);
    }

    public Matrix getImageMatrix() {
        return this.mMatrix;
    }

    public void setSelected(boolean selected) {
        super.setSelected(selected);
    }

    public void setAlpha(int alpha) {
        if (alpha < 0 || alpha > 255) {
            throw new IllegalArgumentException("alpha must be in [0, 255]");
        }
        this.mImageAlpha = alpha;
        applyDrawableEffects();
    }

    private android.content.res.ColorStateList mImageTintList;
    private PorterDuff.Mode mImageTintMode;

    public void setImageTintList(android.content.res.ColorStateList tint) {
        this.mImageTintList = tint;
    }

    public android.content.res.ColorStateList getImageTintList() {
        return this.mImageTintList;
    }

    public void setImageTintMode(PorterDuff.Mode mode) {
        this.mImageTintMode = mode;
    }

    public PorterDuff.Mode getImageTintMode() {
        return this.mImageTintMode;
    }

    public void setBaseline(int baseline) {
    }

    public void setCropToPadding(boolean cropToPadding) {
    }

    public int getImageAlpha() {
        return mImageAlpha;
    }

    private void applyDrawableEffects() {
        if (mDrawable == null) return;
        mDrawable.setAlpha(mImageAlpha);
        mDrawable.setColorFilter(mColorFilter);
    }
}
