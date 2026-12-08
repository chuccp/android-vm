package android.media;

import android.graphics.Bitmap;
import android.graphics.drawable.Icon;
import android.net.Uri;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

/** Immutable media item description used by media browser/session APIs. */
public class MediaDescription implements Parcelable {
    private final CharSequence mTitle;
    private final CharSequence mSubtitle;
    private final CharSequence mDescription;
    private final Bitmap mIconBitmap;
    private final Uri mIconUri;
    private final Bundle mExtras;
    private final Icon mIcon;
    private final Uri mMediaUri;

    private MediaDescription(Builder builder) {
        mTitle = builder.mTitle;
        mSubtitle = builder.mSubtitle;
        mDescription = builder.mDescription;
        mIconBitmap = builder.mIconBitmap;
        mIconUri = builder.mIconUri;
        mExtras = builder.mExtras;
        mIcon = builder.mIcon;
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
        return mIconBitmap;
    }

    public Uri getIconUri() {
        return mIconUri;
    }

    public Bundle getExtras() {
        return mExtras;
    }

    public Icon getIcon() {
        return mIcon;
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
        dest.writeString(mTitle == null ? null : mTitle.toString());
        dest.writeString(mSubtitle == null ? null : mSubtitle.toString());
        dest.writeString(mDescription == null ? null : mDescription.toString());
        dest.writeValue(mIconBitmap);
        dest.writeValue(mIconUri);
        dest.writeBundle(mExtras);
        dest.writeValue(mIcon);
        dest.writeValue(mMediaUri);
    }

    public static final class Builder {
        private CharSequence mTitle;
        private CharSequence mSubtitle;
        private CharSequence mDescription;
        private Bitmap mIconBitmap;
        private Uri mIconUri;
        private Bundle mExtras;
        private Icon mIcon;
        private Uri mMediaUri;

        public Builder() {}

        public Builder(MediaDescription source) {
            if (source == null) return;
            mTitle = source.mTitle;
            mSubtitle = source.mSubtitle;
            mDescription = source.mDescription;
            mIconBitmap = source.mIconBitmap;
            mIconUri = source.mIconUri;
            mExtras = source.mExtras;
            mIcon = source.mIcon;
            mMediaUri = source.mMediaUri;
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

        public Builder setIconBitmap(Bitmap iconBitmap) {
            mIconBitmap = iconBitmap;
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

        public Builder setIcon(Icon icon) {
            mIcon = icon;
            return this;
        }

        public Builder setMediaUri(Uri mediaUri) {
            mMediaUri = mediaUri;
            return this;
        }

        public MediaDescription build() {
            return new MediaDescription(this);
        }
    }
}
