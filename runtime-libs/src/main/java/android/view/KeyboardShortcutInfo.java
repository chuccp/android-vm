package android.view;

import android.os.Parcel;
import android.os.Parcelable;

/** Label and key chord for a keyboard shortcut. */
public final class KeyboardShortcutInfo implements Parcelable {
    private final CharSequence label;
    private final char baseCharacter;
    private final int keycode;
    private final int modifiers;

    public KeyboardShortcutInfo(CharSequence label, char baseCharacter, int modifiers) {
        this.label = label;
        this.baseCharacter = baseCharacter;
        this.keycode = KeyEvent.KEYCODE_UNKNOWN;
        this.modifiers = modifiers;
    }

    public KeyboardShortcutInfo(CharSequence label, int keycode, int modifiers) {
        this.label = label;
        this.baseCharacter = '\0';
        this.keycode = keycode;
        this.modifiers = modifiers;
    }

    private KeyboardShortcutInfo(Parcel in) {
        label = in.readString();
        baseCharacter = in.readInt() == 0 ? '\0' : in.readString().charAt(0);
        keycode = in.readInt();
        modifiers = in.readInt();
    }

    public CharSequence getLabel() { return label; }
    public char getBaseCharacter() { return baseCharacter; }
    public int getKeycode() { return keycode; }
    public int getModifiers() { return modifiers; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeString(label == null ? null : label.toString());
        boolean hasCharacter = baseCharacter != '\0';
        out.writeInt(hasCharacter ? 1 : 0);
        if (hasCharacter) out.writeString(String.valueOf(baseCharacter));
        out.writeInt(keycode);
        out.writeInt(modifiers);
    }
    public static final Parcelable.Creator<KeyboardShortcutInfo> CREATOR =
            new Parcelable.Creator<KeyboardShortcutInfo>() {
                @Override public KeyboardShortcutInfo createFromParcel(Parcel in) {
                    return new KeyboardShortcutInfo(in);
                }
                @Override public KeyboardShortcutInfo[] newArray(int size) {
                    return new KeyboardShortcutInfo[size];
                }
            };
}
