package android.view;

import android.content.ClipData;
import android.net.Uri;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

/** Structured payload exchanged by drag-and-drop, clipboard and input-method APIs. */
public final class ContentInfo implements Parcelable {
    public static final int SOURCE_APP = 0;
    public static final int SOURCE_CLIPBOARD = 1;
    public static final int SOURCE_INPUT_METHOD = 2;
    public static final int SOURCE_DRAG_AND_DROP = 3;
    public static final int SOURCE_AUTOFILL = 4;
    public static final int SOURCE_PROCESS_TEXT = 5;
    public static final int FLAG_CONVERT_TO_PLAIN_TEXT = 1;

    private final ClipData clip;
    private final int source;
    private final int flags;
    private final Uri linkUri;
    private final Bundle extras;

    private ContentInfo(Builder builder) {
        clip = builder.clip;
        source = builder.source;
        flags = builder.flags;
        linkUri = builder.linkUri;
        extras = builder.extras;
    }

    private ContentInfo(Parcel in) {
        clip = in.readParcelable(ClipData.class.getClassLoader());
        source = in.readInt();
        flags = in.readInt();
        String uri = in.readString();
        linkUri = uri == null ? null : Uri.parse(uri);
        extras = in.readBundle();
    }

    public ClipData getClip() { return clip; }
    public int getSource() { return source; }
    public int getFlags() { return flags; }
    public Uri getLinkUri() { return linkUri; }
    public Bundle getExtras() { return extras; }

    @Override public String toString() {
        return "ContentInfo{clip=" + clip + ", source=" + source + ", flags=" + flags
                + ", linkUri=" + linkUri + '}';
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int parcelFlags) {
        out.writeParcelable(clip, parcelFlags);
        out.writeInt(source);
        out.writeInt(flags);
        out.writeString(linkUri == null ? null : linkUri.toString());
        out.writeBundle(extras);
    }

    public static final class Builder {
        private ClipData clip;
        private int source;
        private int flags;
        private Uri linkUri;
        private Bundle extras;

        public Builder(ClipData clip, int source) {
            setClip(clip);
            setSource(source);
        }

        public Builder(ContentInfo other) {
            if (other == null) throw new NullPointerException("other");
            clip = other.clip;
            source = other.source;
            flags = other.flags;
            linkUri = other.linkUri;
            extras = other.extras;
        }

        public Builder setClip(ClipData value) {
            if (value == null) throw new NullPointerException("clip");
            clip = value;
            return this;
        }
        public Builder setSource(int value) {
            if (value < SOURCE_APP || value > SOURCE_PROCESS_TEXT) {
                throw new IllegalArgumentException("Invalid source: " + value);
            }
            source = value;
            return this;
        }
        public Builder setFlags(int value) { flags = value; return this; }
        public Builder setLinkUri(Uri value) { linkUri = value; return this; }
        public Builder setExtras(Bundle value) { extras = value; return this; }
        public ContentInfo build() {
            if (clip == null) throw new IllegalStateException("ClipData is required");
            return new ContentInfo(this);
        }
    }

    public static final Parcelable.Creator<ContentInfo> CREATOR =
            new Parcelable.Creator<ContentInfo>() {
                @Override public ContentInfo createFromParcel(Parcel in) {
                    return new ContentInfo(in);
                }
                @Override public ContentInfo[] newArray(int size) {
                    return new ContentInfo[size];
                }
            };
}
