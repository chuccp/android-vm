package android.autofill;

import android.os.Parcel;
import android.os.Parcelable;

/** Typed value associated with an autofill field. */
public final class AutofillValue implements Parcelable {
    private final Object value;
    private final int type;

    private AutofillValue(Object value, int type) {
        this.value = value;
        this.type = type;
    }

    public static AutofillValue forText(CharSequence value) {
        return new AutofillValue(value == null ? null : value.toString(), 1);
    }
    public static AutofillValue forToggle(boolean value) {
        return new AutofillValue(value, 2);
    }
    public static AutofillValue forList(int value) {
        return new AutofillValue(value, 3);
    }
    public static AutofillValue forDate(long value) {
        return new AutofillValue(value, 4);
    }
    public static AutofillValue forTime(long value) {
        return new AutofillValue(value, 5);
    }

    public boolean isText() { return type == 1; }
    public boolean isToggle() { return type == 2; }
    public boolean isList() { return type == 3; }
    public boolean isDate() { return type == 4; }
    public boolean isTime() { return type == 5; }
    public CharSequence getTextValue() { return isText() ? (CharSequence) value : null; }
    public boolean getToggleValue() { return isToggle() && (Boolean) value; }
    public int getListValue() { return isList() ? (Integer) value : 0; }
    public long getDateValue() { return isDate() ? (Long) value : 0L; }
    public long getTimeValue() { return isTime() ? (Long) value : 0L; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(type);
        if (type == 1) out.writeString((String) value);
        else if (type == 3) out.writeInt((Integer) value);
        else out.writeLong(type == 2 ? ((Boolean) value ? 1L : 0L) : (Long) value);
    }
    @Override public String toString() { return String.valueOf(value); }
    public static final Parcelable.Creator<AutofillValue> CREATOR =
            new Parcelable.Creator<AutofillValue>() {
                @Override public AutofillValue createFromParcel(Parcel in) {
                    int type = in.readInt();
                    if (type == 1) return forText(in.readString());
                    if (type == 3) return forList(in.readInt());
                    if (type == 2) return forToggle(in.readLong() != 0);
                    return type == 4 ? forDate(in.readLong()) : forTime(in.readLong());
                }
                @Override public AutofillValue[] newArray(int size) {
                    return new AutofillValue[size];
                }
            };
}
