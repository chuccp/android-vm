package android.media;

import android.graphics.Bitmap;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.Collections;
import java.util.Set;
import java.util.TreeSet;

/** Immutable metadata shared by media sessions and controllers. */
public final class MediaMetadata implements Parcelable {
    public static final String METADATA_KEY_TITLE = "android.media.metadata.TITLE";
    public static final String METADATA_KEY_ARTIST = "android.media.metadata.ARTIST";
    public static final String METADATA_KEY_ALBUM = "android.media.metadata.ALBUM";
    public static final String METADATA_KEY_DISPLAY_TITLE =
            "android.media.metadata.DISPLAY_TITLE";
    public static final String METADATA_KEY_DURATION = "android.media.metadata.DURATION";
    public static final String METADATA_KEY_TRACK_NUMBER =
            "android.media.metadata.TRACK_NUMBER";
    public static final String METADATA_KEY_NUM_TRACKS = "android.media.metadata.NUM_TRACKS";
    public static final String METADATA_KEY_ALBUM_ART = "android.media.metadata.ALBUM_ART";
    public static final String METADATA_KEY_ART = "android.media.metadata.ART";
    public static final String METADATA_KEY_RATING = "android.media.metadata.RATING";

    private final Bundle mBundle;

    private MediaMetadata(Builder builder) {
        mBundle = new Bundle(builder.mBundle);
    }

    public boolean containsKey(String key) {
        return mBundle.containsKey(key);
    }

    public CharSequence getText(String key) {
        return mBundle.getCharSequence(key);
    }

    public String getString(String key) {
        CharSequence value = getText(key);
        return value == null ? null : value.toString();
    }

    public long getLong(String key) {
        return mBundle.getLong(key, 0L);
    }

    public Bitmap getBitmap(String key) {
        Object value = mBundle.get(key);
        return value instanceof Bitmap ? (Bitmap) value : null;
    }

    public Rating getRating(String key) {
        Object value = mBundle.get(key);
        return value instanceof Rating ? (Rating) value : null;
    }

    public Set<String> keySet() {
        return Collections.unmodifiableSet(new TreeSet<>(mBundle.keySet()));
    }

    public Bundle getExtras() {
        return mBundle.getBundle(Builder.EXTRA_BUNDLE);
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeBundle(mBundle);
    }

    public static final class Builder {
        private static final String EXTRA_BUNDLE = "android.media.metadata.EXTRA_BUNDLE";
        private final Bundle mBundle = new Bundle();

        public Builder() {}

        public Builder(MediaMetadata source) {
            if (source != null) mBundle.putAll(source.mBundle);
        }

        public Builder putText(String key, CharSequence value) {
            if (value == null) mBundle.remove(key);
            else mBundle.putCharSequence(key, value);
            return this;
        }

        public Builder putString(String key, String value) {
            if (value == null) mBundle.remove(key);
            else mBundle.putString(key, value);
            return this;
        }

        public Builder putLong(String key, long value) {
            mBundle.putLong(key, value);
            return this;
        }

        public Builder putBitmap(String key, Bitmap value) {
            if (value == null) mBundle.remove(key);
            else mBundle.putValue(key, value);
            return this;
        }

        public Builder putRating(String key, Rating value) {
            if (value == null) mBundle.remove(key);
            else mBundle.putValue(key, value);
            return this;
        }

        public Builder setExtras(Bundle extras) {
            if (extras == null) mBundle.remove(EXTRA_BUNDLE);
            else mBundle.putBundle(EXTRA_BUNDLE, new Bundle(extras));
            return this;
        }

        public MediaMetadata build() {
            return new MediaMetadata(this);
        }
    }
}
