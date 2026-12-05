package android.view;

import android.os.Parcel;
import android.os.Parcelable;

import java.util.Locale;

/** Built-in keyboard character mapping used by guest input events. */
public class KeyCharacterMap implements Parcelable {
    public static final int BUILT_IN_KEYBOARD = 0;
    public static final int VIRTUAL_KEYBOARD = -1;
    public static final int NUMERIC = 1;
    public static final int PREDICTIVE = 2;
    public static final int ALPHA = 3;
    public static final int FULL = 4;
    public static final int SPECIAL_FUNCTION = 5;
    public static final char HEX_INPUT = '\uEF00';
    public static final char PICKER_DIALOG_INPUT = '\uEF01';
    public static final int MODIFIER_BEHAVIOR_CHORDED = 0;
    public static final int MODIFIER_BEHAVIOR_CHORDED_OR_TOGGLED = 1;
    public static final int COMBINING_ACCENT = 0x80000000;
    public static final int COMBINING_ACCENT_MASK = 0x7FFFFFFF;

    private static final KeyCharacterMap ALPHA_MAP =
            new KeyCharacterMap(BUILT_IN_KEYBOARD, ALPHA);
    private final int deviceId;
    private final int keyboardType;

    private KeyCharacterMap(int deviceId, int keyboardType) {
        this.deviceId = deviceId;
        this.keyboardType = keyboardType;
    }

    private KeyCharacterMap(Parcel in) {
        deviceId = in.readInt();
        keyboardType = in.readInt();
    }

    public static class KeyData {
        public static final int META_LENGTH = 4;
        public char displayLabel;
        public char[] meta = new char[META_LENGTH];
        public char number;
        public KeyData() { }
    }

    public static class UnavailableException extends android.util.AndroidRuntimeException {
        public UnavailableException(String message) { super(message); }
    }

    public static KeyCharacterMap load(int deviceId) {
        if (deviceId < -1) throw new UnavailableException("Invalid device id " + deviceId);
        return ALPHA_MAP;
    }

    public static boolean deviceHasKey(int keyCode) {
        return getUnshifted(keyCode) != 0 || isSpecialKey(keyCode);
    }

    public static boolean[] deviceHasKeys(int[] keyCodes) {
        boolean[] out = new boolean[keyCodes == null ? 0 : keyCodes.length];
        for (int i = 0; i < out.length; i++) out[i] = deviceHasKey(keyCodes[i]);
        return out;
    }

    public int get(int keyCode, int metaState) {
        char value = getUnshifted(keyCode);
        if (value == 0) return 0;
        boolean shifted = (metaState & (KeyEvent.META_SHIFT_ON
                | KeyEvent.META_CAPS_LOCK_ON)) != 0;
        return shifted && Character.isLetter(value)
                ? Character.toUpperCase(value) : value;
    }

    public char getNumber(int keyCode) {
        char value = getUnshifted(keyCode);
        if (value >= '0' && value <= '9') return value;
        switch (keyCode) {
            case KeyEvent.KEYCODE_SPACE: return ' ';
            case KeyEvent.KEYCODE_PLUS: return '+';
            case KeyEvent.KEYCODE_MINUS: return '-';
            default: return 0;
        }
    }

    public char getMatch(int keyCode, char[] chars) {
        return getMatch(keyCode, chars, 0);
    }

    public char getMatch(int keyCode, char[] chars, int metaState) {
        if (chars == null) return 0;
        char value = (char) get(keyCode, metaState);
        char lower = Character.toLowerCase(value);
        for (char candidate : chars) {
            if (Character.toLowerCase(candidate) == lower) return candidate;
        }
        return 0;
    }

    public char getDisplayLabel(int keyCode) { return getUnshifted(keyCode); }

    public boolean getKeyData(int keyCode, KeyData result) {
        if (result == null) throw new NullPointerException("result");
        char base = getUnshifted(keyCode);
        if (base == 0 && !isSpecialKey(keyCode)) return false;
        result.displayLabel = base;
        result.number = getNumber(keyCode);
        result.meta[0] = base;
        result.meta[1] = Character.toUpperCase(base);
        result.meta[2] = base;
        result.meta[3] = base;
        return true;
    }

    public KeyEvent[] getEvents(char[] chars) {
        if (chars == null) return null;
        KeyEvent[] events = new KeyEvent[chars.length * 2];
        long now = android.os.SystemClock.uptimeMillis();
        int out = 0;
        for (char value : chars) {
            int code = keyCodeFor(value);
            int meta = Character.isUpperCase(value) ? KeyEvent.META_SHIFT_ON : 0;
            events[out++] = new KeyEvent(now, now, KeyEvent.ACTION_DOWN, code, 0, meta);
            events[out++] = new KeyEvent(now, now, KeyEvent.ACTION_UP, code, 0, meta);
        }
        return events;
    }

    public static int getDeadChar(int accent, int c) {
        if (accent == 0 || c == 0) return 0;
        String normalized = java.text.Normalizer.normalize(
                String.valueOf((char) accent) + (char) c, java.text.Normalizer.Form.NFC);
        return normalized.length() == 1 ? normalized.charAt(0) : 0;
    }

    public int getKeyboardType() { return keyboardType; }
    public int getModifierBehavior() { return MODIFIER_BEHAVIOR_CHORDED; }
    public boolean isPrintingKey(int keyCode) {
        char value = getUnshifted(keyCode);
        return value != 0 && !Character.isISOControl(value);
    }

    @Override public boolean equals(Object other) {
        return other instanceof KeyCharacterMap
                && deviceId == ((KeyCharacterMap) other).deviceId
                && keyboardType == ((KeyCharacterMap) other).keyboardType;
    }
    @Override public int hashCode() { return 31 * deviceId + keyboardType; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(deviceId);
        out.writeInt(keyboardType);
    }

    private static boolean isSpecialKey(int code) {
        return code == KeyEvent.KEYCODE_ENTER || code == KeyEvent.KEYCODE_DEL
                || code == KeyEvent.KEYCODE_TAB || code == KeyEvent.KEYCODE_SPACE
                || code == KeyEvent.KEYCODE_ESCAPE;
    }

    private static char getUnshifted(int keyCode) {
        if (keyCode >= KeyEvent.KEYCODE_0 && keyCode <= KeyEvent.KEYCODE_9)
            return (char) ('0' + keyCode - KeyEvent.KEYCODE_0);
        if (keyCode >= KeyEvent.KEYCODE_A && keyCode <= KeyEvent.KEYCODE_Z)
            return (char) ('a' + keyCode - KeyEvent.KEYCODE_A);
        switch (keyCode) {
            case KeyEvent.KEYCODE_SPACE: return ' ';
            case KeyEvent.KEYCODE_TAB: return '\t';
            case KeyEvent.KEYCODE_ENTER: return '\n';
            case KeyEvent.KEYCODE_MINUS: return '-';
            case KeyEvent.KEYCODE_PLUS: return '=';
            default: return 0;
        }
    }

    private static int keyCodeFor(char value) {
        if (value >= '0' && value <= '9') return KeyEvent.KEYCODE_0 + value - '0';
        char lower = Character.toLowerCase(value);
        if (lower >= 'a' && lower <= 'z') return KeyEvent.KEYCODE_A + lower - 'a';
        if (value == ' ') return KeyEvent.KEYCODE_SPACE;
        if (value == '\n' || value == '\r') return KeyEvent.KEYCODE_ENTER;
        if (value == '\t') return KeyEvent.KEYCODE_TAB;
        return KeyEvent.KEYCODE_UNKNOWN;
    }

    public static final Parcelable.Creator<KeyCharacterMap> CREATOR =
            new Parcelable.Creator<KeyCharacterMap>() {
                @Override public KeyCharacterMap createFromParcel(Parcel in) {
                    return new KeyCharacterMap(in);
                }
                @Override public KeyCharacterMap[] newArray(int size) {
                    return new KeyCharacterMap[size];
                }
            };
}
