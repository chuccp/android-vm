package android.view;

import android.content.ClipData;
import android.net.Uri;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

public final class ContentInfo implements Parcelable {
    public static final int SOURCE_APP = 1;
    public static final int SOURCE_CLIPBOARD = 2;
    public static final int SOURCE_INPUT_METHOD = 3;
    public static final int SOURCE_DRAG_AND_DROP = 4;
    public static final int SOURCE_AUTOFILL = 5;
    public static final int SOURCE_PROCESS_TEXT = 6;
    public static final int FLAG_CONVERT_TO_PLAIN_TEXT = 1;

    private final ClipData mClip;
    private final int mSource;
    private final int mFlags;
    private final Uri mLinkUri;
    private final Bundle mExtras;

    private ContentInfo(ClipData clip, int source, int flags, Uri linkUri, Bundle extras) {
        mClip = clip;
        mSource = source;
        mFlags = flags;
        mLinkUri = linkUri;
        mExtras = extras;
    }

    public static ContentInfo fromClip(ClipData clip) {
        return new ContentInfo(clip, SOURCE_APP, 0, null, null);
    }

    public ClipData getClip() { return mClip; }
    public int getSource() { return mSource; }
    public int getFlags() { return mFlags; }
    public Uri getLinkUri() { return mLinkUri; }
    public Bundle getExtras() { return mExtras; }

    @Override
    public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(mSource);
        dest.writeInt(mFlags);
    }

    public static final Parcelable.Creator<ContentInfo> CREATOR =
            new Parcelable.Creator<ContentInfo>() {
                @Override
                public ContentInfo createFromParcel(Parcel source) {
                    return new ContentInfo(null, source.readInt(), source.readInt(), null, null);
                }

                @Override
                public ContentInfo[] newArray(int size) {
                    return new ContentInfo[size];
                }
            };
}
