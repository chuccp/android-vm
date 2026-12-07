package android.view.inputmethod;

/** Metadata attached to a focused editor. */
public class EditorInfo {
    public static final int IME_ACTION_UNSPECIFIED = 0;
    public static final int IME_ACTION_NONE = 1;
    public static final int IME_ACTION_GO = 2;
    public static final int IME_ACTION_SEARCH = 3;
    public static final int IME_ACTION_SEND = 4;
    public static final int IME_ACTION_NEXT = 5;
    public static final int IME_ACTION_DONE = 6;
    public static final int IME_ACTION_PREVIOUS = 7;
    public static final int IME_MASK_ACTION = 0xff;
    public static final int IME_FLAG_NO_PERSONALIZED_LEARNING = 0x01000000;

    public int inputType;
    public int imeOptions;
    public int initialSelStart = -1;
    public int initialSelEnd = -1;
    public int initialCapsMode;
    public int actionId;
    public int fieldId;
    public String fieldName;
    public String packageName;
    public String privateImeOptions;
    public String[] contentMimeTypes;
    public CharSequence hintText;
    public CharSequence label;
    public CharSequence actionLabel;
    public android.os.Bundle extras;

    public EditorInfo() {}
}
