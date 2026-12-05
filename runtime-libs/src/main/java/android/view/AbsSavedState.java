package android.view;

import android.os.Parcel;
import android.os.Parcelable;

/** Base saved-state wrapper matching Parcelable super-state semantics. */
public abstract class AbsSavedState implements Parcelable {
    public static final AbsSavedState EMPTY_STATE = new AbsSavedState() { };
    private final Parcelable superState;

    protected AbsSavedState(Parcelable superState) {
        this.superState = superState;
    }

    protected AbsSavedState(Parcel source) {
        this(source, null);
    }

    protected AbsSavedState(Parcel source, ClassLoader loader) {
        Parcelable state = source.readParcelable(loader);
        this.superState = state == null ? EMPTY_STATE : state;
    }

    private AbsSavedState() {
        superState = null;
    }

    public final Parcelable getSuperState() { return superState; }
    @Override public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeParcelable(superState, flags);
    }

    public static final Parcelable.Creator<AbsSavedState> CREATOR =
            new Parcelable.ClassLoaderCreator<AbsSavedState>() {
                @Override
                public AbsSavedState createFromParcel(Parcel source, ClassLoader loader) {
                    Parcelable state = source.readParcelable(loader);
                    if (state == null) return EMPTY_STATE;
                    return new AbsSavedState(state) { };
                }
                @Override
                public AbsSavedState createFromParcel(Parcel source) {
                    return createFromParcel(source, null);
                }
                @Override public AbsSavedState[] newArray(int size) {
                    return new AbsSavedState[size];
                }
            };
}
