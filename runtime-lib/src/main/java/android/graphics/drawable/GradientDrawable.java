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

    /** VM 资源解析桥：按 AOSP Orientation 枚举序号设置渐变方向。 */
    public void setOrientationIndex(int index) {
        Orientation[] values = Orientation.values();
        if (index >= 0 && index < values.length) mOrientation = values[index];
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
        if (canvas == null) return;
        android.graphics.Rect bounds = getBounds();
        if (bounds.isEmpty()) return;
        float left = bounds.left;
        float top = bounds.top;
        float right = bounds.right;
        float bottom = bounds.bottom;

        // AOSP GradientDrawable.draw：按 shape / 颜色（或渐变）/ 圆角 / 描边
        // 直接向 Canvas 产出绘制命令。自定义控件（如下划线/指示器）会直接持有
        // GradientDrawable 并在 onDraw 里调用 draw(canvas)，不能只依赖 View
        // 背景快照，否则该控件自绘内容会缺失。
        android.graphics.Paint paint = new android.graphics.Paint();
        paint.setAntiAlias(true);

        int fillColor = mColorStateList != null
                ? mColorStateList.getColorForState(getState(), 0)
                : mColor;
        if (mColors != null && mColors.length >= 2) {
            int[] colors = mColors.clone();
            float alphaScale = mAlpha / 255f;
            if (alphaScale < 1f) {
                for (int i = 0; i < colors.length; i++) {
                    int a = (int) ((colors[i] >>> 24) * alphaScale);
                    colors[i] = (a << 24) | (colors[i] & 0x00ffffff);
                }
            }
            float x0 = left;
            float y0 = top;
            float x1 = left;
            float y1 = bottom;
            if (mOrientation != null) {
                switch (mOrientation) {
                    case LEFT_RIGHT:
                    case RIGHT_LEFT:
                        x0 = left;
                        x1 = right;
                        y0 = top;
                        y1 = top;
                        if (mOrientation == Orientation.RIGHT_LEFT) {
                            x0 = right;
                            x1 = left;
                        }
                        break;
                    case BOTTOM_TOP:
                        y0 = bottom;
                        y1 = top;
                        break;
                    case BL_TR:
                        x0 = left; y0 = bottom; x1 = right; y1 = top;
                        break;
                    case BR_TL:
                        x0 = right; y0 = bottom; x1 = left; y1 = top;
                        break;
                    case TR_BL:
                        x0 = right; y0 = top; x1 = left; y1 = bottom;
                        break;
                    case TL_BR:
                    case TOP_BOTTOM:
                    default:
                        break;
                }
            }
            paint.setShader(new android.graphics.LinearGradient(
                    x0, y0, x1, y1, colors, null,
                    android.graphics.Shader.TileMode.CLAMP));
        } else {
            int a = (int) (((fillColor >>> 24) * mAlpha) / 255f);
            paint.setColor((a << 24) | (fillColor & 0x00ffffff));
        }

        boolean hasStroke = mStrokeWidth > 0;
        if (hasStroke) {
            paint.setStyle(android.graphics.Paint.Style.FILL);
        }
        drawShape(canvas, paint, left, top, right, bottom, false);

        if (hasStroke) {
            int strokeColor = mStrokeColorStateList != null
                    ? mStrokeColorStateList.getColorForState(getState(), mStrokeColor)
                    : mStrokeColor;
            int sa = (int) (((strokeColor >>> 24) * mAlpha) / 255f);
            paint.setShader(null);
            paint.setColor((sa << 24) | (strokeColor & 0x00ffffff));
            paint.setStyle(android.graphics.Paint.Style.STROKE);
            paint.setStrokeWidth(mStrokeWidth);
            drawShape(canvas, paint, left, top, right, bottom, true);
        }
    }

    private void drawShape(Canvas canvas, android.graphics.Paint paint,
                           float left, float top, float right, float bottom,
                           boolean strokePass) {
        float w = right - left;
        float h = bottom - top;
        if (w <= 0 || h <= 0) return;
        if (mShape == OVAL) {
            canvas.drawOval(new android.graphics.RectF(left, top, right, bottom), paint);
            return;
        }
        if (mShape == LINE) {
            if (mStrokeWidth > 0) {
                paint.setStyle(android.graphics.Paint.Style.STROKE);
                paint.setStrokeWidth(mStrokeWidth);
            }
            float cy = (top + bottom) * 0.5f;
            canvas.drawLine(left, cy, right, cy, paint);
            return;
        }
        if (mShape == RING) {
            canvas.drawOval(new android.graphics.RectF(left, top, right, bottom), paint);
            return;
        }
        float[] radii = mCornerRadii;
        if (radii != null && radii.length >= 8) {
            boolean any = false;
            for (int i = 0; i < 8; i++) if (radii[i] > 0f) { any = true; break; }
            if (any) {
                float[] clamped = new float[8];
                for (int i = 0; i < 8; i += 2) {
                    float rx = Math.min(radii[i], w * 0.5f);
                    float ry = Math.min(radii[i + 1], h * 0.5f);
                    clamped[i] = rx;
                    clamped[i + 1] = ry;
                }
                boolean uniform = true;
                for (int i = 2; i < 8; i++) {
                    if (clamped[i] != clamped[i % 2]) { uniform = false; break; }
                }
                if (uniform) {
                    canvas.drawRoundRect(left, top, right, bottom,
                            clamped[0], clamped[1], paint);
                } else {
                    android.graphics.Path path = new android.graphics.Path();
                    path.addRoundRect(new android.graphics.RectF(left, top, right, bottom),
                            clamped, android.graphics.Path.Direction.CW);
                    canvas.drawPath(path, paint);
                }
                return;
            }
        }
        if (mCornerRadius > 0f) {
            float r = Math.min(mCornerRadius, Math.min(w, h) * 0.5f);
            canvas.drawRoundRect(left, top, right, bottom, r, r, paint);
            return;
        }
        canvas.drawRect(left, top, right, bottom, paint);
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
