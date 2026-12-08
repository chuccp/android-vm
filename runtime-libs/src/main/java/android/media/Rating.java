package android.media;

import android.os.Parcel;
import android.os.Parcelable;

/** Immutable media rating with Android's style-specific value contract. */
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

    private Rating(Parcel source) {
        mRatingStyle = source.readInt();
        mRatingValue = source.readFloat();
        mRated = source.readInt() != 0;
    }

    public static Rating newUnratedRating(int ratingStyle) {
        checkStyle(ratingStyle);
        return new Rating(ratingStyle, -1.0f, false);
    }

    public static Rating newHeartRating(boolean hasHeart) {
        return new Rating(RATING_HEART, hasHeart ? 1.0f : 0.0f, true);
    }

    public static Rating newThumbRating(boolean thumbIsUp) {
        return new Rating(RATING_THUMB_UP_DOWN, thumbIsUp ? 1.0f : 0.0f, true);
    }

    public static Rating newStarRating(int starRatingStyle, float starRating) {
        if (starRatingStyle != RATING_3_STARS
                && starRatingStyle != RATING_4_STARS
                && starRatingStyle != RATING_5_STARS) {
            throw new IllegalArgumentException("invalid star rating style");
        }
        if (starRating < 0 || starRating > starRatingStyle - RATING_3_STARS + 3) {
            throw new IllegalArgumentException("invalid star rating");
        }
        return new Rating(starRatingStyle, starRating, true);
    }

    public static Rating newPercentageRating(float percent) {
        if (percent < 0 || percent > 100) {
            throw new IllegalArgumentException("invalid percentage");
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
        if (mRatingStyle != RATING_HEART) return false;
        return mRatingValue == 1.0f;
    }

    public boolean isThumbUp() {
        if (mRatingStyle != RATING_THUMB_UP_DOWN) return false;
        return mRatingValue == 1.0f;
    }

    public float getStarRating() {
        if (mRatingStyle != RATING_3_STARS
                && mRatingStyle != RATING_4_STARS
                && mRatingStyle != RATING_5_STARS) {
            return -1.0f;
        }
        return mRatingValue;
    }

    public float getPercentRating() {
        return mRatingStyle == RATING_PERCENTAGE ? mRatingValue : -1.0f;
    }

    @Override
    public int describeContents() {
        return mRatingStyle;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(mRatingStyle);
        dest.writeFloat(mRatingValue);
        dest.writeInt(mRated ? 1 : 0);
    }

    private static void checkStyle(int ratingStyle) {
        if (ratingStyle < RATING_HEART || ratingStyle > RATING_PERCENTAGE) {
            throw new IllegalArgumentException("invalid rating style");
        }
    }
}
