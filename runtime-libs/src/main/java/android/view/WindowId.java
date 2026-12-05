package android.view;

import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;

/** Stable identity and focus observers for one window. */
public class WindowId implements Parcelable {
    private static volatile boolean sFocused = true;
    private final int id;
    private final ArrayList<FocusObserver> observers = new ArrayList<FocusObserver>();

    WindowId(int id) { this.id = id; }

    private WindowId(Parcel in) { id = in.readInt(); }

    public abstract static class FocusObserver {
        public abstract void onFocusGained(WindowId token);
        public abstract void onFocusLost(WindowId token);
    }

    public boolean isFocused() { return sFocused; }

    public void registerFocusObserver(FocusObserver observer) {
        if (observer == null) throw new NullPointerException("observer");
        synchronized (observers) {
            if (!observers.contains(observer)) observers.add(observer);
        }
    }

    public void unregisterFocusObserver(FocusObserver observer) {
        synchronized (observers) { observers.remove(observer); }
    }

    static void dispatchFocusChanged(boolean focused) {
        sFocused = focused;
    }

    @Override public boolean equals(Object other) {
        return other instanceof WindowId && id == ((WindowId) other).id;
    }
    @Override public int hashCode() { return id; }
    @Override public String toString() { return "WindowId{" + id + '}'; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) { out.writeInt(id); }

    public static final Parcelable.Creator<WindowId> CREATOR =
            new Parcelable.Creator<WindowId>() {
                @Override public WindowId createFromParcel(Parcel in) {
                    return new WindowId(in);
                }
                @Override public WindowId[] newArray(int size) { return new WindowId[size]; }
            };
}
