package android.content;

import android.os.Parcel;
import android.os.Parcelable;

/** MIME type and label metadata for clipboard data. */
public class ClipDescription implements Parcelable {
    public static final String MIMETYPE_TEXT_PLAIN = "text/plain";
    public static final String MIMETYPE_TEXT_HTML = "text/html";
    public static final String MIMETYPE_TEXT_URILIST = "text/uri-list";
    public static final String MIMETYPE_TEXT_INTENT = "text/vnd.android.intent";

    private final CharSequence mLabel;
    private final String[] mMimeTypes;

    public ClipDescription(CharSequence label, String[] mimeTypes) {
        mLabel = label;
        mMimeTypes = mimeTypes == null ? new String[0] : mimeTypes.clone();
    }

    public ClipDescription(ClipDescription other) {
        mLabel = other == null ? null : other.mLabel;
        mMimeTypes = other == null ? new String[0] : other.mMimeTypes.clone();
    }

    public CharSequence getLabel() { return mLabel; }
    public String getMimeType(int index) { return mMimeTypes[index]; }
    public int getMimeTypeCount() { return mMimeTypes.length; }
    public String[] filterMimeTypes(String mimeType) { return null; }

    public boolean hasMimeType(String mimeType) {
        if (mimeType == null) return false;
        for (String candidate : mMimeTypes) {
            if (mimeType.equals(candidate)
                    || candidate.endsWith("/*") && mimeType.startsWith(
                            candidate.substring(0, candidate.length() - 1))) return true;
        }
        return false;
    }

    public boolean compareMimeTypes(String concreteType, String desiredType) {
        return concreteType != null && desiredType != null
                && (concreteType.equals(desiredType)
                || desiredType.endsWith("/*") && concreteType.startsWith(
                        desiredType.substring(0, desiredType.length() - 1)));
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) {
        dest.writeString(mLabel == null ? null : mLabel.toString());
        dest.writeStringArray(mMimeTypes);
    }

    public static final Parcelable.Creator<ClipDescription> CREATOR =
            new Parcelable.Creator<ClipDescription>() {
                @Override public ClipDescription createFromParcel(Parcel in) {
                    return new ClipDescription(in.readString(), in.createStringArray());
                }
                @Override public ClipDescription[] newArray(int size) {
                    return new ClipDescription[size];
                }
            };
}
