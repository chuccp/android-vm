package android.view.inputmethod;

import android.os.Parcel;
import android.os.Parcelable;

public class ExtractedTextRequest implements Parcelable {
    public int flags;
    public int hintMaxChars;
    public int hintMaxLines;
    public int token;

    public ExtractedTextRequest() {
    }

    @Override
    public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(this.flags);
        dest.writeInt(hintMaxChars);
        dest.writeInt(hintMaxLines);
        dest.writeInt(token);
    }

    public static final Parcelable.Creator<ExtractedTextRequest> CREATOR =
            new Parcelable.Creator<ExtractedTextRequest>() {
                @Override
                public ExtractedTextRequest createFromParcel(Parcel source) {
                    ExtractedTextRequest target = new ExtractedTextRequest();
                    target.flags = source.readInt();
                    target.hintMaxChars = source.readInt();
                    target.hintMaxLines = source.readInt();
                    target.token = source.readInt();
                    return target;
                }

                @Override
                public ExtractedTextRequest[] newArray(int size) {
                    return new ExtractedTextRequest[size];
                }
            };
}
