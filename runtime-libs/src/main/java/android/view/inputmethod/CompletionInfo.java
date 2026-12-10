package android.view.inputmethod;

import android.os.Parcel;
import android.os.Parcelable;

public final class CompletionInfo implements Parcelable {
    private final long mId;
    private final int mPosition;
    private final CharSequence mText;
    private final CharSequence mLabel;

    public CompletionInfo(long id, int position, CharSequence text) {
        this(id, position, text, null);
    }

    public CompletionInfo(long id, int position, CharSequence text, CharSequence label) {
        mId = id;
        mPosition = position;
        mText = text;
        mLabel = label;
    }

    public long getId() { return mId; }
    public int getPosition() { return mPosition; }
    public CharSequence getText() { return mText; }
    public CharSequence getLabel() { return mLabel != null ? mLabel : mText; }

    @Override
    public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeLong(mId);
        dest.writeInt(mPosition);
        dest.writeString(mText == null ? null : mText.toString());
        dest.writeString(mLabel == null ? null : mLabel.toString());
    }

    public static final Parcelable.Creator<CompletionInfo> CREATOR =
            new Parcelable.Creator<CompletionInfo>() {
                @Override
                public CompletionInfo createFromParcel(Parcel source) {
                    return new CompletionInfo(source.readLong(), source.readInt(),
                            source.readString(), source.readString());
                }

                @Override
                public CompletionInfo[] newArray(int size) {
                    return new CompletionInfo[size];
                }
            };
}
