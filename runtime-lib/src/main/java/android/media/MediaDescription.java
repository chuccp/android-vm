package android.media;

import android.graphics.Bitmap;
import android.graphics.drawable.Icon;
import android.net.Uri;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

/** Simple description of a media item. */
public class MediaDescription implements Parcelable {
    private final CharSequence mTitle;
    private final CharSequence mSubtitle;
    private final CharSequence mDescription;
    private final Bitmap mIcon;
    private final Uri mIconUri;
    private final Bundle mExtras;
    private final String mMediaId;
    private final Uri mMediaUri;

    private MediaDescription(Builder builder) {
        mTitle = builder.mTitle;
        mSubtitle = builder.mSubtitle;
        mDescription = builder.mDescription;
        mIcon = builder.mIcon;
        mIconUri = builder.mIconUri;
        mExtras = builder.mExtras;
        mMediaId = builder.mMediaId;
        mMediaUri = builder.mMediaUri;
    }

    public CharSequence getTitle() {
        return mTitle;
    }

    public CharSequence getSubtitle() {
        return mSubtitle;
    }

    public CharSequence getDescription() {
        return mDescription;
    }

    public Bitmap getIconBitmap() {
        return mIcon;
    }

    public Uri getIconUri() {
        return mIconUri;
    }

    public Bundle getExtras() {
        return mExtras;
    }

    public String getMediaId() {
        return mMediaId;
    }

    public Uri getMediaUri() {
        return mMediaUri;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeValue(mTitle);
        dest.writeValue(mSubtitle);
        dest.writeValue(mDescription);
        // mIcon 类型 android.graphics.Bitmap 尚未实现 Parcelable，写 null 占位。
        dest.writeInt(0);
        dest.writeString(mIconUri == null ? null : mIconUri.toString());
        dest.writeBundle(mExtras);
        dest.writeString(mMediaId);
        dest.writeString(mMediaUri == null ? null : mMediaUri.toString());
    }

    public static final Parcelable.Creator<MediaDescription> CREATOR =
            new Parcelable.Creator<MediaDescription>() {
                @Override
                public MediaDescription createFromParcel(Parcel source) {
                    ClassLoader loader = MediaDescription.class.getClassLoader();
                    CharSequence title = (CharSequence) source.readValue(loader);
                    CharSequence subtitle = (CharSequence) source.readValue(loader);
                    CharSequence description = (CharSequence) source.readValue(loader);
                    source.readInt(); // mIcon 占位
                    String iconUri = source.readString();
                    Bundle extras = source.readBundle(loader);
                    String mediaId = source.readString();
                    String mediaUri = source.readString();
                    return new Builder()
                            .setTitle(title)
                            .setSubtitle(subtitle)
                            .setDescription(description)
                            .setIconUri(iconUri == null ? null : Uri.parse(iconUri))
                            .setExtras(extras)
                            .setMediaId(mediaId)
                            .setMediaUri(mediaUri == null ? null : Uri.parse(mediaUri))
                            .build();
                }

                @Override
                public MediaDescription[] newArray(int size) {
                    return new MediaDescription[size];
                }
            };

    /** Builder for {@link MediaDescription}. */
    public static class Builder {
        CharSequence mTitle;
        CharSequence mSubtitle;
        CharSequence mDescription;
        Bitmap mIcon;
        Uri mIconUri;
        Bundle mExtras;
        String mMediaId;
        Uri mMediaUri;

        public Builder() {
        }

        public Builder setTitle(CharSequence title) {
            mTitle = title;
            return this;
        }

        public Builder setSubtitle(CharSequence subtitle) {
            mSubtitle = subtitle;
            return this;
        }

        public Builder setDescription(CharSequence description) {
            mDescription = description;
            return this;
        }

        public Builder setIconBitmap(Bitmap icon) {
            mIcon = icon;
            return this;
        }

        public Builder setIconUri(Uri iconUri) {
            mIconUri = iconUri;
            return this;
        }

        public Builder setExtras(Bundle extras) {
            mExtras = extras;
            return this;
        }

        public Builder setMediaId(String mediaId) {
            mMediaId = mediaId;
            return this;
        }

        public Builder setMediaUri(Uri mediaUri) {
            mMediaUri = mediaUri;
            return this;
        }

        public Builder setIcon(Icon icon) {
            return this;
        }

        public MediaDescription build() {
            return new MediaDescription(this);
        }
    }
}