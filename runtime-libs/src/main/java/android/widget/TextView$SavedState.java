package android.widget;

import android.os.Parcel;
import android.os.Parcelable;
import android.text.TextUtils;
import android.view.View$BaseSavedState;

public class TextView$SavedState extends View$BaseSavedState {
    CharSequence text;
    int selectionStart;
    int selectionEnd;

    TextView$SavedState(Parcelable superState) {
        super(superState);
    }

    TextView$SavedState(Parcel source, ClassLoader loader) {
        super(source, loader);
        text = source.readString();
        selectionStart = source.readInt();
        selectionEnd = source.readInt();
    }

    @Override public void writeToParcel(Parcel out, int flags) {
        super.writeToParcel(out, flags);
        out.writeString(text == null ? null : text.toString());
        out.writeInt(selectionStart);
        out.writeInt(selectionEnd);
    }

    @Override public String toString() {
        return "TextView.SavedState{text=" + text
                + ", selection=" + selectionStart + ".." + selectionEnd + '}';
    }

    public static final Parcelable.ClassLoaderCreator<TextView$SavedState> CREATOR =
            new Parcelable.ClassLoaderCreator<TextView$SavedState>() {
                @Override public TextView$SavedState createFromParcel(
                        Parcel source, ClassLoader loader) {
                    return new TextView$SavedState(source, loader);
                }
                @Override public TextView$SavedState createFromParcel(Parcel source) {
                    return new TextView$SavedState(source, null);
                }
                @Override public TextView$SavedState[] newArray(int size) {
                    return new TextView$SavedState[size];
                }
            };
}
