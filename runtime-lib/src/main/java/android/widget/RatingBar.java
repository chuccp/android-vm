package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.RatingBar（lib owner）。
 *
 * <p>状态面 + OnRatingBarChangeListener。
 */
public class RatingBar extends ProgressBar {

    public RatingBar(Context context) {
        super(context);
    }

    public RatingBar(Context context, android.util.AttributeSet attrs) {
        this(context, attrs, 0x010100cc);
    }

    public RatingBar(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }

    public RatingBar(Context context, android.util.AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        if (attrs != null) {
            android.content.res.TypedArray a = context.obtainStyledAttributes(
                    attrs, new int[]{0x01010144, 0x01010145, 0x01010146, 0x01010147});
            if (a != null) {
                mNumStars = a.getInt(0, mNumStars);
                mRating = a.getFloat(1, mRating);
                mIsIndicator = a.getBoolean(3, mIsIndicator);
                a.recycle();
            }
        }
    }

    public interface OnRatingBarChangeListener {
        void onRatingChanged(RatingBar ratingBar, float rating, boolean fromUser);
    }

    private OnRatingBarChangeListener mOnRatingBarChangeListener;
    private float mRating;
    private int mNumStars = 5;
    private boolean mIsIndicator;

    /** 对应 Widget.Material.RatingBar 的 wrap_content 星条尺寸。 */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        float density = 1f;
        if (getContext() != null && getContext().getResources() != null) {
            density = getContext().getResources().getDisplayMetrics().density;
        }
        if (density <= 0f) density = 1f;
        int stars = mNumStars > 0 ? mNumStars : 5;
        int desiredWidth = Math.round(stars * 48f * density)
                + getPaddingLeft() + getPaddingRight();
        int desiredHeight = Math.round(57f * density)
                + getPaddingTop() + getPaddingBottom();
        int width = resolveSize(desiredWidth, widthMeasureSpec);
        int height = MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.EXACTLY
                ? MeasureSpec.getSize(heightMeasureSpec) : desiredHeight;
        setMeasuredDimension(width, height);
    }

    public void setOnRatingBarChangeListener(OnRatingBarChangeListener listener) {
        mOnRatingBarChangeListener = listener;
    }

    public void setRating(float rating) {
        mRating = rating;
    }

    public float getRating() {
        return mRating;
    }

    public void setNumStars(int numStars) {
        if (mNumStars != numStars) {
            mNumStars = numStars;
            requestLayout();
        }
    }

    public int getNumStars() {
        return mNumStars;
    }

    public void setIsIndicator(boolean isIndicator) {
        mIsIndicator = isIndicator;
    }

    public boolean isIndicator() {
        return mIsIndicator;
    }

    public void setStepSize(float stepSize) {
    }

    /** 宿主 RatingBar 语义回灌入口。 */
    public void onHostRatingChanged(float rating) {
        mRating = rating;
        if (mOnRatingBarChangeListener != null) {
            mOnRatingBarChangeListener.onRatingChanged(this, rating, true);
        }
    }
}
