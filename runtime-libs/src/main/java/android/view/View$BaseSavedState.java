package android.view;

import android.os.Parcel;
import android.os.Parcelable;

/** Saved state base used by custom View subclasses. */
public class View$BaseSavedState extends AbsSavedState {
    public View$BaseSavedState(Parcelable superState) {
        super(superState);
    }
    public View$BaseSavedState(Parcel source) {
        super(source);
    }
    public View$BaseSavedState(Parcel source, ClassLoader loader) {
        super(source, loader);
    }
    @Override public void writeToParcel(Parcel out, int flags) {
        super.writeToParcel(out, flags);
    }
    public static final Parcelable.ClassLoaderCreator<View$BaseSavedState> CREATOR =
            new Parcelable.ClassLoaderCreator<View$BaseSavedState>() {
                @Override public View$BaseSavedState createFromParcel(
                        Parcel source, ClassLoader loader) {
                    return new View$BaseSavedState(source, loader);
                }
                @Override public View$BaseSavedState createFromParcel(Parcel source) {
                    return new View$BaseSavedState(source);
                }
                @Override public View$BaseSavedState[] newArray(int size) {
                    return new View$BaseSavedState[size];
                }
            };
}
