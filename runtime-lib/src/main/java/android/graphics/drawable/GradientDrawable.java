package android.graphics.drawable;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.PixelFormat;

/**
 * Guest 侧 android.graphics.drawable.GradientDrawable（lib owner）。
 *
 * <p>形状/圆角/描边/渐变的状态面；像素由宿主渲染面按节点属性绘制。
 * 自定义控件（LoadingIndicatorView 等）构造时创建它，缺类会让直跑线
 * 以 NoClassDefFoundError 中断。
 */
public class GradientDrawable extends Drawable {

    public static final int RECTANGLE = 0;
    public static final int OVAL = 1;
    public static final int LINE = 2;
    public static final int RING = 3;

    public enum Orientation {
        TOP_BOTTOM,
        TR_BL,
        RIGHT_LEFT,
        BR_TL,
        BOTTOM_TOP,
        BL_TR,
        LEFT_RIGHT,
        TL_BR
    }

    private int mShape = RECTANGLE;
    private int mColor;
    private android.content.res.ColorStateList mColorStateList;
    private Orientation mOrientation;
    private int[] mColors;
    private float mCornerRadius;
    private float[] mCornerRadii;
    private int mStrokeWidth;
    private int mStrokeColor;
    private android.content.res.ColorStateList mStrokeColorStateList;
    private float mDashWidth;
    private float mDashGap;
    private int mGradientType;
    private int mAlpha = 255;
    private int mIntrinsicWidth;
    private int mIntrinsicHeight;

    public GradientDrawable() {
    }

    public GradientDrawable(Orientation orientation, int[] colors) {
        mOrientation = orientation;
        if (colors != null) {
            mColors = colors.clone();
            if (colors.length > 0) mColor = colors[0];
        }
    }

    /** AOSP 同形：纯色填充。 */
    public void setColor(int argb) {
        android.util.Log.i("NestVmBgDbg", "GradientDrawable.setColor(0x" + Integer.toHexString(argb) + ")");
        mColor = argb;
        mColorStateList = null;
        mColors = null;
    }

    public void setColors(int[] colors) {
        setColors(colors, null);
    }

    public void setColors(int[] colors, float[] offsets) {
        if (colors == null) {
            mColors = null;
            return;
        }
        mColors = colors.clone();
        if (colors.length > 0) mColor = colors[0];
    }

    public void setOrientation(Orientation orientation) {
        mOrientation = orientation;
    }

    public Orientation getOrientation() {
        return mOrientation;
    }

    public void setColor(android.content.res.ColorStateList colorStateList) {
        mColorStateList = colorStateList;
        if (colorStateList != null) {
            mColor = colorStateList.getDefaultColor();
        }
    }

    public android.content.res.ColorStateList getColor() {
        if (mColorStateList != null) return mColorStateList;
        return android.content.res.ColorStateList.valueOf(mColor);
    }

    public int[] getColors() {
        return mColors == null ? null : mColors.clone();
    }

    public void setIntrinsicSize(int width, int height) {
        mIntrinsicWidth = width;
        mIntrinsicHeight = height;
    }

    @Override
    public int getIntrinsicWidth() {
        return mIntrinsicWidth;
    }

    @Override
    public int getIntrinsicHeight() {
        return mIntrinsicHeight;
    }

    public void setShape(int shape) {
        mShape = shape;
    }

    public int getShape() {
        return mShape;
    }

    public void setCornerRadius(float radius) {
        mCornerRadius = radius;
    }

    public float getCornerRadius() {
        return mCornerRadius;
    }

    public void setCornerRadii(float[] radii) {
        mCornerRadii = radii;
    }

    public void setStroke(int width, int color) {
        mStrokeWidth = width;
        mStrokeColor = color;
        mStrokeColorStateList = null;
    }

    public void setStroke(int width, android.content.res.ColorStateList colorStateList) {
        mStrokeWidth = width;
        mStrokeColorStateList = colorStateList;
        if (colorStateList != null) {
            mStrokeColor = colorStateList.getDefaultColor();
        }
    }

    public void setStroke(int width, int color, float dashWidth, float dashGap) {
        mStrokeWidth = width;
        mStrokeColor = color;
        mDashWidth = dashWidth;
        mDashGap = dashGap;
    }

    public void setGradientType(int gradient) {
        mGradientType = gradient;
    }

    public int getGradientType() {
        return mGradientType;
    }

    public void setGradientCenter(float x, float y) {
    }

    public void setGradientRadius(float gradientRadius) {
    }

    public void setUseLevel(boolean useLevel) {
    }

    public void setSize(int width, int height) {
    }

    public void setBounds(int left, int top, int right, int bottom) {
        super.setBounds(left, top, right, bottom);
    }

    @Override
    public void draw(Canvas canvas) {
    }

    @Override
    public void setAlpha(int alpha) {
        mAlpha = alpha;
        super.setAlpha(alpha);
    }

    public int getAlpha() {
        return mAlpha;
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
        super.setColorFilter(colorFilter);
    }

    @Override
    public int getOpacity() {
        return mAlpha < 255 ? PixelFormat.TRANSLUCENT : PixelFormat.OPAQUE;
    }

    /** 形状/圆角/描边可随状态变化（AOSP 语义）。 */
    @Override
    public boolean isStateful() {
        return false;
    }

    @Override
    public ConstantState getConstantState() {
        return new GradientState(this);
    }

    private static final class GradientState extends ConstantState {
        private final int mShape;
        private final int mColor;
        private final android.content.res.ColorStateList mColorStateList;
        private final Orientation mOrientation;
        private final int[] mColors;
        private final float mCornerRadius;
        private final float[] mCornerRadii;
        private final int mStrokeWidth;
        private final int mStrokeColor;
        private final android.content.res.ColorStateList mStrokeColorStateList;
        private final float mDashWidth;
        private final float mDashGap;
        private final int mGradientType;
        private final int mAlpha;
        private final int mIntrinsicWidth;
        private final int mIntrinsicHeight;

        GradientState(GradientDrawable g) {
            mShape = g.mShape;
            mColor = g.mColor;
            mColorStateList = g.mColorStateList;
            mOrientation = g.mOrientation;
            mColors = g.mColors == null ? null : g.mColors.clone();
            mCornerRadius = g.mCornerRadius;
            mCornerRadii = g.mCornerRadii == null ? null : g.mCornerRadii.clone();
            mStrokeWidth = g.mStrokeWidth;
            mStrokeColor = g.mStrokeColor;
            mStrokeColorStateList = g.mStrokeColorStateList;
            mDashWidth = g.mDashWidth;
            mDashGap = g.mDashGap;
            mGradientType = g.mGradientType;
            mAlpha = g.mAlpha;
            mIntrinsicWidth = g.mIntrinsicWidth;
            mIntrinsicHeight = g.mIntrinsicHeight;
        }

        @Override
        public Drawable newDrawable() {
            GradientDrawable g = new GradientDrawable();
            g.mShape = mShape;
            g.mColor = mColor;
            g.mColorStateList = mColorStateList;
            g.mOrientation = mOrientation;
            g.mColors = mColors == null ? null : mColors.clone();
            g.mCornerRadius = mCornerRadius;
            g.mCornerRadii = mCornerRadii == null ? null : mCornerRadii.clone();
            g.mStrokeWidth = mStrokeWidth;
            g.mStrokeColor = mStrokeColor;
            g.mStrokeColorStateList = mStrokeColorStateList;
            g.mDashWidth = mDashWidth;
            g.mDashGap = mDashGap;
            g.mGradientType = mGradientType;
            g.mAlpha = mAlpha;
            g.mIntrinsicWidth = mIntrinsicWidth;
            g.mIntrinsicHeight = mIntrinsicHeight;
            return g;
        }
    }
}
