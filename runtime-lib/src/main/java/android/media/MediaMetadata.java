package android.media;

import android.graphics.Bitmap;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.Set;

/** Metadata describing a media item. */
public final class MediaMetadata implements Parcelable {
    public static final String METADATA_KEY_ALBUM = "android.media.metadata.ALBUM";
    public static final String METADATA_KEY_ALBUM_ARTIST = "android.media.metadata.ALBUM_ARTIST";
    public static final String METADATA_KEY_ARTIST = "android.media.metadata.ARTIST";
    public static final String METADATA_KEY_ART = "android.media.metadata.ART";
    public static final String METADATA_KEY_ART_URI = "android.media.metadata.ART_URI";
    public static final String METADATA_KEY_ALBUM_ART_URI = "android.media.metadata.ALBUM_ART_URI";
    public static final String METADATA_KEY_AUTHOR = "android.media.metadata.AUTHOR";
    public static final String METADATA_KEY_COMPOSER = "android.media.metadata.COMPOSER";
    public static final String METADATA_KEY_COMPILATION = "android.media.metadata.COMPILATION";
    public static final String METADATA_KEY_DATE = "android.media.metadata.DATE";
    public static final String METADATA_KEY_DISC_NUMBER = "android.media.metadata.DISC_NUMBER";
    public static final String METADATA_KEY_DURATION = "android.media.metadata.DURATION";
    public static final String METADATA_KEY_GENRE = "android.media.metadata.GENRE";
    public static final String METADATA_KEY_MEDIA_ID = "android.media.metadata.MEDIA_ID";
    public static final String METADATA_KEY_MIME_TYPE = "android.media.metadata.MIME_TYPE";
    public static final String METADATA_KEY_NUM_TRACKS = "android.media.metadata.NUM_TRACKS";
    public static final String METADATA_KEY_PRODUCTION_YEAR =
            "android.media.metadata.PRODUCTION_YEAR";
    public static final String METADATA_KEY_TRACK_NUMBER =
            "android.media.metadata.TRACK_NUMBER";
    public static final String METADATA_KEY_TITLE = "android.media.metadata.TITLE";
    public static final String METADATA_KEY_WRITER = "android.media.metadata.WRITER";
    public static final String METADATA_KEY_DISPLAY_TITLE =
            "android.media.metadata.DISPLAY_TITLE";
    public static final String METADATA_KEY_DISPLAY_SUBTITLE =
            "android.media.metadata.DISPLAY_SUBTITLE";
    public static final String METADATA_KEY_DISPLAY_DESCRIPTION =
            "android.media.metadata.DISPLAY_DESCRIPTION";
    public static final String METADATA_KEY_DISPLAY_ICON =
            "android.media.metadata.DISPLAY_ICON";
    public static final String METADATA_KEY_DISPLAY_ICON_URI =
            "android.media.metadata.DISPLAY_ICON_URI";
    public static final String METADATA_KEY_BT_FOLDER_TYPE =
            "android.media.metadata.BT_FOLDER_TYPE";

    private final Bundle mBundle;

    private MediaMetadata(Bundle bundle) {
        mBundle = new Bundle(bundle == null ? new Bundle() : bundle);
    }

    public boolean containsKey(String key) {
        return mBundle.containsKey(key);
    }

    public CharSequence getText(String key) {
        return mBundle.getCharSequence(key);
    }

    public String getString(String key) {
        CharSequence value = mBundle.getCharSequence(key);
        return value != null ? value.toString() : null;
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
        return mBundle.keySet();
    }

    public Bundle getExtras() {
        return null;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeBundle(mBundle);
    }

    public static final Parcelable.Creator<MediaMetadata> CREATOR =
            new Parcelable.Creator<MediaMetadata>() {
                @Override
                public MediaMetadata createFromParcel(Parcel source) {
                    return new MediaMetadata(source.readBundle(
                            MediaMetadata.class.getClassLoader()));
                }

                @Override
                public MediaMetadata[] newArray(int size) {
                    return new MediaMetadata[size];
                }
            };

    /** Builder for {@link MediaMetadata}. */
    public static final class Builder {
        private final Bundle mBundle = new Bundle();

        public Builder() {
        }

        public Builder(MediaMetadata source) {
            if (source != null) {
                mBundle.putAll(source.mBundle);
            }
        }

        public Builder putText(String key, CharSequence value) {
            if (value == null) mBundle.remove(key);
            else mBundle.putCharSequence(key, value);
            return this;
        }

        public Builder putString(String key, String value) {
            return putText(key, value);
        }

        public Builder putLong(String key, long value) {
            mBundle.putLong(key, value);
            return this;
        }

        public Builder putBitmap(String key, Bitmap value) {
            return this;
        }

        public Builder putRating(String key, Rating value) {
            return this;
        }

        public Builder putTextArray(String key, CharSequence[] value) {
            return this;
        }

        public MediaMetadata build() {
            return new MediaMetadata(mBundle);
        }
    }
}