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
        super(context, attrs);
    }

    public RatingBar(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public RatingBar(Context context, android.util.AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public interface OnRatingBarChangeListener {
        void onRatingChanged(RatingBar ratingBar, float rating, boolean fromUser);
    }

    private OnRatingBarChangeListener mOnRatingBarChangeListener;
    private float mRating;
    private int mNumStars = 5;
    private boolean mIsIndicator;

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
        mNumStars = numStars;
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
}
