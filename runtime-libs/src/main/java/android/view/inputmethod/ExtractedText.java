package android.view.inputmethod;

import android.os.Parcel;
import android.os.Parcelable;

public class ExtractedText implements Parcelable {
    public static final int FLAG_SINGLE_LINE = 0x00000001;
    public static final int FLAG_SELECTING = 0x00000002;

    public int flags;
    public int startOffset;
    public int partialStartOffset;
    public int partialEndOffset;
    public int selectionStart;
    public int selectionEnd;
    public CharSequence text;
    public CharSequence hint;

    public ExtractedText() {
    }

    @Override
    public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(this.flags);
        dest.writeInt(startOffset);
        dest.writeInt(partialStartOffset);
        dest.writeInt(partialEndOffset);
        dest.writeInt(selectionStart);
        dest.writeInt(selectionEnd);
        dest.writeString(text == null ? null : text.toString());
        dest.writeString(hint == null ? null : hint.toString());
    }

    public static final Parcelable.Creator<ExtractedText> CREATOR =
            new Parcelable.Creator<ExtractedText>() {
                @Override
                public ExtractedText createFromParcel(Parcel source) {
                    ExtractedText target = new ExtractedText();
                    target.flags = source.readInt();
                    target.startOffset = source.readInt();
                    target.partialStartOffset = source.readInt();
                    target.partialEndOffset = source.readInt();
                    target.selectionStart = source.readInt();
                    target.selectionEnd = source.readInt();
                    target.text = source.readString();
                    target.hint = source.readString();
                    return target;
                }

                @Override
                public ExtractedText[] newArray(int size) {
                    return new ExtractedText[size];
                }
            };
}
