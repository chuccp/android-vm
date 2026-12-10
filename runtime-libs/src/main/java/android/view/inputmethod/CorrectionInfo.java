package android.view.inputmethod;

import android.os.Parcel;
import android.os.Parcelable;

public final class CorrectionInfo implements Parcelable {
    private final int mOffset;
    private final CharSequence mOldText;
    private final CharSequence mNewText;

    public CorrectionInfo(int offset, CharSequence oldText, CharSequence newText) {
        mOffset = offset;
        mOldText = oldText;
        mNewText = newText;
    }

    public int getOffset() { return mOffset; }
    public CharSequence getOldText() { return mOldText; }
    public CharSequence getNewText() { return mNewText; }

    @Override
    public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(mOffset);
        dest.writeString(mOldText == null ? null : mOldText.toString());
        dest.writeString(mNewText == null ? null : mNewText.toString());
    }

    public static final Parcelable.Creator<CorrectionInfo> CREATOR =
            new Parcelable.Creator<CorrectionInfo>() {
                @Override
                public CorrectionInfo createFromParcel(Parcel source) {
                    return new CorrectionInfo(source.readInt(), source.readString(),
                            source.readString());
                }

                @Override
                public CorrectionInfo[] newArray(int size) {
                    return new CorrectionInfo[size];
                }
            };
}
