package android.view.inputmethod;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

/** Description of an editor being edited by an IME. */
public class EditorInfo implements Parcelable {
    public static final int IME_ACTION_UNSPECIFIED = 0;
    public static final int IME_ACTION_NONE = 1;
    public static final int IME_ACTION_GO = 2;
    public static final int IME_ACTION_SEARCH = 3;
    public static final int IME_ACTION_SEND = 4;
    public static final int IME_ACTION_NEXT = 5;
    public static final int IME_ACTION_DONE = 6;
    public static final int IME_ACTION_PREVIOUS = 7;

    public static final int IME_FLAG_NO_EXTRACT_UI = 0x10000000;
    public static final int IME_FLAG_NO_ACCESSORY_ACTION = 0x20000000;
    public static final int IME_FLAG_NO_ENTER_ACTION = 0x40000000;
    public static final int IME_FLAG_NAVIGATE_NEXT = 0x08000000;
    public static final int IME_FLAG_NAVIGATE_PREVIOUS = 0x04000000;
    public static final int IME_FLAG_NO_FULLSCREEN = 0x02000000;
    public static final int IME_FLAG_FORCE_ASCII = 0x80000000;

    public int inputType;
    public int imeOptions;
    public int initialSelStart = -1;
    public int initialSelEnd = -1;
    public int initialCapsMode;
    public CharSequence hintText;
    public CharSequence label;
    public int actionId;
    public CharSequence actionLabel;
    public String packageName;
    public String fieldId;
    public String fieldName;
    public String[] contentMimeTypes;
    public Bundle extras;

    public EditorInfo() {
    }

    public void makeCompatible(EditorInfo target) {
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(inputType);
        dest.writeInt(imeOptions);
        dest.writeInt(initialSelStart);
        dest.writeInt(initialSelEnd);
        dest.writeInt(initialCapsMode);
        dest.writeValue(hintText);
        dest.writeValue(label);
        dest.writeInt(actionId);
        dest.writeValue(actionLabel);
        dest.writeString(packageName);
        dest.writeString(fieldId);
        dest.writeString(fieldName);
        dest.writeStringArray(contentMimeTypes);
        dest.writeBundle(extras);
    }

    public static final Creator<EditorInfo> CREATOR = new Creator<EditorInfo>() {
        @Override
        public EditorInfo createFromParcel(Parcel source) {
            EditorInfo info = new EditorInfo();
            ClassLoader loader = EditorInfo.class.getClassLoader();
            info.inputType = source.readInt();
            info.imeOptions = source.readInt();
            info.initialSelStart = source.readInt();
            info.initialSelEnd = source.readInt();
            info.initialCapsMode = source.readInt();
            info.hintText = (CharSequence) source.readValue(loader);
            info.label = (CharSequence) source.readValue(loader);
            info.actionId = source.readInt();
            info.actionLabel = (CharSequence) source.readValue(loader);
            info.packageName = source.readString();
            info.fieldId = source.readString();
            info.fieldName = source.readString();
            info.contentMimeTypes = source.createStringArray();
            info.extras = source.readBundle(loader);
            return info;
        }

        @Override
        public EditorInfo[] newArray(int size) {
            return new EditorInfo[size];
        }
    };
}