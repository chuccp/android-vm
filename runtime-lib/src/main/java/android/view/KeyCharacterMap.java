package android.view;

/**
 * Guest 侧 android.view.KeyCharacterMap（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class KeyCharacterMap implements android.os.Parcelable {

    public static final int ALPHA = 3;
    public static final int BUILT_IN_KEYBOARD = 0;
    public static final int COMBINING_ACCENT = -2147483648;
    public static final int COMBINING_ACCENT_MASK = 2147483647;
    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int FULL = 4;
    public static final char HEX_INPUT = (char) 61184;
    public static final int MODIFIER_BEHAVIOR_CHORDED = 0;
    public static final int MODIFIER_BEHAVIOR_CHORDED_OR_TOGGLED = 1;
    public static final int NUMERIC = 1;
    public static final char PICKER_DIALOG_INPUT = (char) 61185;
    public static final int PREDICTIVE = 2;
    public static final int SPECIAL_FUNCTION = 5;
    public static final int VIRTUAL_KEYBOARD = -1;

    public KeyCharacterMap() {
    }

    public void finalize() {
    }

    public static android.view.KeyCharacterMap load(int a0) {
        return new android.view.KeyCharacterMap();
    }

    public int get(int a0, int a1) {
        return 0;
    }

    public char getNumber(int a0) {
        return (char) 0;
    }

    public char getMatch(int a0, char[] a1) {
        return (char) 0;
    }

    public char getMatch(int a0, char[] a1, int a2) {
        return (char) 0;
    }

    public char getDisplayLabel(int a0) {
        return (char) 0;
    }

    public static int getDeadChar(int a0, int a1) {
        return 0;
    }

    public boolean getKeyData(int a0, android.view.KeyCharacterMap.KeyData a1) {
        return false;
    }

    public android.view.KeyEvent[] getEvents(char[] a0) {
        return null;
    }

    public boolean isPrintingKey(int a0) {
        return false;
    }

    public int getKeyboardType() {
        return 0;
    }

    public int getModifierBehavior() {
        return 0;
    }

    public static boolean deviceHasKey(int a0) {
        return false;
    }

    public static boolean[] deviceHasKeys(int[] a0) {
        return null;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int describeContents() {
        return 0;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public class KeyData {

        public static final int META_LENGTH = 4;
        public char displayLabel = (char) 0;
        public char[] meta = null;
        public char number = (char) 0;

        public KeyData() {
        }
    }

    public class UnavailableException extends android.util.AndroidRuntimeException {

        public UnavailableException() {
        }

        public UnavailableException(java.lang.String a0) {
        }
    }
}
