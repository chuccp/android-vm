package android.media;

import android.os.Parcel;
import android.os.Parcelable;

/** Rating attached to a media item. */
public final class Rating implements Parcelable {
    public static final int RATING_NONE = 0;
    public static final int RATING_HEART = 1;
    public static final int RATING_THUMB_UP_DOWN = 2;
    public static final int RATING_3_STARS = 3;
    public static final int RATING_4_STARS = 4;
    public static final int RATING_5_STARS = 5;
    public static final int RATING_PERCENTAGE = 6;

    private final int mRatingStyle;
    private final float mRatingValue;
    private final boolean mRated;

    private Rating(int ratingStyle, float ratingValue, boolean rated) {
        mRatingStyle = ratingStyle;
        mRatingValue = ratingValue;
        mRated = rated;
    }

    public static Rating newHeartRating(boolean hasHeart) {
        return new Rating(RATING_HEART, hasHeart ? 1f : 0f, true);
    }

    public static Rating newThumbRating(boolean thumbIsUp) {
        return new Rating(RATING_THUMB_UP_DOWN, thumbIsUp ? 1f : 0f, true);
    }

    public static Rating newStarRating(int starRatingStyle, float starRating) {
        float max = starRatingStyle == RATING_3_STARS ? 3f
                : starRatingStyle == RATING_4_STARS ? 4f : 5f;
        if (starRating < 0f || starRating > max) {
            throw new IllegalArgumentException("starRating out of range");
        }
        return new Rating(starRatingStyle, starRating, true);
    }

    public static Rating newPercentageRating(float percent) {
        if (percent < 0f || percent > 100f) {
            throw new IllegalArgumentException("percentage out of range");
        }
        return new Rating(RATING_PERCENTAGE, percent, true);
    }

    public boolean isRated() {
        return mRated;
    }

    public int getRatingStyle() {
        return mRatingStyle;
    }

    public boolean hasHeart() {
        return mRatingStyle == RATING_HEART && mRatingValue == 1f;
    }

    public boolean isThumbUp() {
        return mRatingStyle == RATING_THUMB_UP_DOWN && mRatingValue == 1f;
    }

    public float getStarRating() {
        if (mRatingStyle == RATING_3_STARS || mRatingStyle == RATING_4_STARS
                || mRatingStyle == RATING_5_STARS) {
            return mRatingValue;
        }
        return 0f;
    }

    public float getPercentRating() {
        return mRatingStyle == RATING_PERCENTAGE ? mRatingValue : -1f;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(mRatingStyle);
        dest.writeFloat(mRatingValue);
        dest.writeInt(mRated ? 1 : 0);
    }

    public static final Parcelable.Creator<Rating> CREATOR =
            new Parcelable.Creator<Rating>() {
                @Override
                public Rating createFromParcel(Parcel source) {
                    int style = source.readInt();
                    float value = source.readFloat();
                    boolean rated = source.readInt() != 0;
                    return new Rating(style, value, rated);
                }

                @Override
                public Rating[] newArray(int size) {
                    return new Rating[size];
                }
            };
}