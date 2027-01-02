package android.widget;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.RectF;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.View;
import android.view.View.MeasureSpec;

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
    private int mMaxWidth = Integer.MAX_VALUE;
    private int mMaxHeight = Integer.MAX_VALUE;
    private boolean mAdjustViewBounds;
    private Matrix mDrawMatrix;
    private boolean mCropToPadding;

    /**
     * AOSP ImageView 测量口径：按 drawable 固有尺寸 + padding 得出期望尺寸，
     * EXACTLY 取规格，AT_MOST 取 min(期望, 上限)，UNSPECIFIED 取期望。
     * 缺省 View.onMeasure 在 AT_MOST 下直接取满 specSize，会让 match_parent/wrap_content
     * 图片撑满父容器剩余空间（wrap_content 容器随之上限膨胀），是通用布局语义缺口。
     */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        Drawable drawable = getDrawable();
        int widthPadding = getPaddingLeft() + getPaddingRight();
        int heightPadding = getPaddingTop() + getPaddingBottom();
        int desiredWidth = widthPadding;
        int desiredHeight = heightPadding;
        int dw = 0, dh = 0;
        if (drawable != null) {
            dw = drawable.getIntrinsicWidth();
            dh = drawable.getIntrinsicHeight();
            if (dw > 0) desiredWidth += dw;
            if (dh > 0) desiredHeight += dh;
        }
        int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        boolean resizeWidth = widthMode != MeasureSpec.EXACTLY && mAdjustViewBounds;
        boolean resizeHeight = heightMode != MeasureSpec.EXACTLY && mAdjustViewBounds;
        int width = desiredWidth;
        int height = desiredHeight;
        if (drawable != null && dw > 0 && dh > 0 && (resizeWidth || resizeHeight)) {
            // AOSP ImageView.onMeasure adjustViewBounds：按 drawable 固有宽高比，
            // 由已定维度推另一维，并受 maxWidth/maxHeight 与 MeasureSpec 约束。
            if (resizeWidth && !resizeHeight) {
                int h = heightMode == MeasureSpec.EXACTLY ? heightSize : desiredHeight;
                int availH = Math.max(0, h - heightPadding);
                width = (int) ((long) availH * dw / dh) + widthPadding;
                height = h;
            } else if (resizeHeight && !resizeWidth) {
                int w = widthMode == MeasureSpec.EXACTLY ? widthSize : desiredWidth;
                int availW = Math.max(0, w - widthPadding);
                height = (int) ((long) availW * dh / dw) + heightPadding;
                width = w;
            }
            if (width > mMaxWidth) {
                int availW = Math.max(0, mMaxWidth - widthPadding);
                height = (int) ((long) availW * dh / dw) + heightPadding;
                width = mMaxWidth;
            }
            if (height > mMaxHeight) {
                int availH = Math.max(0, mMaxHeight - heightPadding);
                width = (int) ((long) availH * dw / dh) + widthPadding;
                height = mMaxHeight;
            }
        }
        width = resolveAdjustedSize(width, mMaxWidth, widthMeasureSpec);
        height = resolveAdjustedSize(height, mMaxHeight, heightMeasureSpec);
        setMeasuredDimension(width, height);
    }

    private int resolveAdjustedSize(int desiredSize, int maxSize, int measureSpec) {
        int result = desiredSize;
        int specMode = MeasureSpec.getMode(measureSpec);
        int specSize = MeasureSpec.getSize(measureSpec);
        switch (specMode) {
            case MeasureSpec.UNSPECIFIED:
                result = desiredSize;
                break;
            case MeasureSpec.AT_MOST:
                result = Math.min(Math.min(desiredSize, specSize), maxSize);
                break;
            case MeasureSpec.EXACTLY:
                result = specSize;
                break;
        }
        return result;
    }

    /**
     * AOSP ImageView.onDraw：按 ScaleType 计算 drawable 绘制边界/矩阵并绘制。
     * Fresco DraweeView 等继承 ImageView 的控件通过 setImageDrawable 注入顶层
     * drawable，绘制统一走这里。
     */
    @Override
    public void onVisibilityAggregated(boolean isVisible) {
        super.onVisibilityAggregated(isVisible);
        if (mDrawable != null) {
            mDrawable.setVisible(isVisible, false);
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        Drawable d = mDrawable;
        if (d == null) return;
        configureBounds(d);
        int saveCount = canvas.save();
        if (mCropToPadding) {
            canvas.clipRect(0, 0, getWidth(), getHeight());
        }
        canvas.translate(getPaddingLeft(), getPaddingTop());
        if (mDrawMatrix != null) canvas.concat(mDrawMatrix);
        d.draw(canvas);
        canvas.restoreToCount(saveCount);
    }

    private void configureBounds(Drawable d) {
        int dw = d.getIntrinsicWidth();
        int dh = d.getIntrinsicHeight();
        int vw = getWidth() - getPaddingLeft() - getPaddingRight();
        int vh = getHeight() - getPaddingTop() - getPaddingBottom();
        if (vw <= 0 || vh <= 0) {
            d.setBounds(0, 0, 0, 0);
            mDrawMatrix = null;
            return;
        }
        if (dw <= 0 || dh <= 0 || mScaleType == ScaleType.FIT_XY) {
            d.setBounds(0, 0, vw, vh);
            mDrawMatrix = null;
            return;
        }
        d.setBounds(0, 0, dw, dh);
        float scale;
        float dx = 0, dy = 0;
        switch (mScaleType) {
            case FIT_START:
                scale = Math.min(vw / (float) dw, vh / (float) dh);
                mDrawMatrix = scaleMatrix(scale, 0, 0);
                break;
            case FIT_END:
                scale = Math.min(vw / (float) dw, vh / (float) dh);
                mDrawMatrix = scaleMatrix(scale,
                        vw - dw * scale, vh - dh * scale);
                break;
            case FIT_CENTER:
                scale = Math.min(vw / (float) dw, vh / (float) dh);
                mDrawMatrix = scaleMatrix(scale,
                        (vw - dw * scale) * 0.5f, (vh - dh * scale) * 0.5f);
                break;
            case CENTER_CROP:
                scale = Math.max(vw / (float) dw, vh / (float) dh);
                mDrawMatrix = scaleMatrix(scale,
                        (vw - dw * scale) * 0.5f, (vh - dh * scale) * 0.5f);
                break;
            case CENTER_INSIDE:
                scale = Math.min(1.0f, Math.min(vw / (float) dw, vh / (float) dh));
                mDrawMatrix = scaleMatrix(scale,
                        (vw - dw * scale) * 0.5f, (vh - dh * scale) * 0.5f);
                break;
            case CENTER:
                mDrawMatrix = scaleMatrix(1.0f,
                        (vw - dw) * 0.5f, (vh - dh) * 0.5f);
                break;
            default:
                mDrawMatrix = null;
                break;
        }
    }

    private static Matrix scaleMatrix(float scale, float dx, float dy) {
        Matrix m = new Matrix();
        m.setScale(scale, scale);
        if (dx != 0 || dy != 0) m.postTranslate(dx, dy);
        return m;
    }

    public void setCropToPadding(boolean crop) {
        mCropToPadding = crop;
    }

    public void setMaxWidth(int maxWidth) { mMaxWidth = maxWidth; }
    public void setMaxHeight(int maxHeight) { mMaxHeight = maxHeight; }
    public void setAdjustViewBounds(boolean adjustViewBounds) {
        mAdjustViewBounds = adjustViewBounds;
    }
    public boolean getAdjustViewBounds() { return mAdjustViewBounds; }
    public int getMaxWidth() { return mMaxWidth; }
    public int getMaxHeight() { return mMaxHeight; }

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
        if (mDrawable != null) {
            mDrawable.setCallback(null);
        }
        mImageResource = 0;
        mDrawable = drawable;
        if (drawable != null) {
            drawable.setCallback(this);
            drawable.setVisible(getVisibility() == VISIBLE, false);
            drawable.setBounds(0, 0, getWidth(), getHeight());
            // AOSP ImageView.updateDrawableState：stateful drawable（selector 图标等）
            // 装载时即按当前 view 状态选态，而不是等到下一次状态变化。
            if (drawable.isStateful()) drawable.setState(getDrawableState());
        }
        invalidate();
    }

    // AOSP ImageView.drawableStateChanged：View 状态（selected/pressed/enabled…）
    // 变化后把新的 drawable state 传给图像 drawable（StateListDrawable/着色表据此换态）。
    @Override
    protected void drawableStateChanged() {
        super.drawableStateChanged();
        updateDrawableState();
    }

    private void updateDrawableState() {
        if (mDrawable != null && mDrawable.isStateful()) {
            if (mDrawable.setState(getDrawableState())) {
                invalidate();
            }
        }
    }

    public Drawable getDrawable() {
        return mDrawable;
    }

    public void setImageResource(int resId) {
        mImageResource = resId;
        Drawable d = null;
        if (resId != 0) {
            try {
                android.content.res.Resources res = getResources();
                if (res != null) d = res.getDrawable(resId);
            } catch (Throwable t) {
                d = null;
            }
        }
        if (d != null) {
            setImageDrawable(d);
            // 保留资源 id：宿主仍可按 guest APK 资源表装载（等价 AOSP 的
            // Resources.getDrawable + Drawable 固有尺寸测量）；失败也已有 mDrawable 兜底。
            mImageResource = resId;
        } else {
            mDrawable = null;
        }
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

    /** 供 XML/主题枚举属性按 ordinal 写入 ScaleType（AOSP 枚举值即声明顺序）。 */
    public void setScaleTypeOrdinal(int ordinal) {
        ScaleType[] values = ScaleType.values();
        if (ordinal >= 0 && ordinal < values.length) mScaleType = values[ordinal];
    }

    public ScaleType getScaleType() {
        return mScaleType;
    }

    public void setImageTintList(Object tint) {
        if (tint instanceof android.content.res.ColorStateList) {
            int color = ((android.content.res.ColorStateList) tint).getDefaultColor();
            if (color != 0) mImageTintColor = color;
        }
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
