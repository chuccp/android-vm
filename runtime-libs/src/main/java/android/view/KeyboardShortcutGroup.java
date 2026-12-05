package android.view;

import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/** Named collection of keyboard shortcuts. */
public final class KeyboardShortcutGroup implements Parcelable {
    private final CharSequence label;
    private final ArrayList<KeyboardShortcutInfo> items;

    public KeyboardShortcutGroup(CharSequence label) {
        this(label, null);
    }

    public KeyboardShortcutGroup(CharSequence label, List<KeyboardShortcutInfo> items) {
        this.label = label;
        this.items = items == null
                ? new ArrayList<KeyboardShortcutInfo>()
                : new ArrayList<KeyboardShortcutInfo>(items);
    }

    private KeyboardShortcutGroup(Parcel in) {
        label = in.readString();
        items = new ArrayList<KeyboardShortcutInfo>();
        in.readTypedList(items, KeyboardShortcutInfo.CREATOR);
    }

    public CharSequence getLabel() { return label; }
    public List<KeyboardShortcutInfo> getItems() {
        return Collections.unmodifiableList(items);
    }
    public void addItem(KeyboardShortcutInfo item) {
        if (item == null) throw new NullPointerException("item");
        items.add(item);
    }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeString(label == null ? null : label.toString());
        out.writeTypedList(items);
    }
    public static final Parcelable.Creator<KeyboardShortcutGroup> CREATOR =
            new Parcelable.Creator<KeyboardShortcutGroup>() {
                @Override public KeyboardShortcutGroup createFromParcel(Parcel in) {
                    return new KeyboardShortcutGroup(in);
                }
                @Override public KeyboardShortcutGroup[] newArray(int size) {
                    return new KeyboardShortcutGroup[size];
                }
            };
}
