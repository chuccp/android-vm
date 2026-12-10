package android.view.autofill;

import android.os.Parcel;
import android.os.Parcelable;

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
    private AutofillValue(Parcel in) {
        type = in.readInt();
        if (type == 1) value = in.readString();
        else if (type == 3) value = in.readInt();
        else value = in.readLong();
    }
    public boolean isText() { return type == 1; }
    public boolean isToggle() { return type == 2; }
    public boolean isList() { return type == 3; }
    public boolean isDate() { return type == 4; }
    public CharSequence getTextValue() { return isText() ? (CharSequence) value : null; }
    public boolean getToggleValue() { return isToggle() && (Boolean) value; }
    public int getListValue() { return isList() ? (Integer) value : 0; }
    public long getDateValue() { return isDate() ? (Long) value : 0L; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(type);
        if (type == 1) out.writeString((String) value);
        else if (type == 3) out.writeInt((Integer) value);
        else if (type == 2) out.writeLong((Boolean) value ? 1L : 0L);
        else out.writeLong((Long) value);
    }
    @Override public boolean equals(Object other) {
        if (!(other instanceof AutofillValue)) return false;
        AutofillValue candidate = (AutofillValue) other;
        return type == candidate.type && (value == null
                ? candidate.value == null : value.equals(candidate.value));
    }
    @Override public int hashCode() { return 31 * type + (value == null ? 0 : value.hashCode()); }
    @Override public String toString() { return String.valueOf(value); }
    public static final Parcelable.Creator<AutofillValue> CREATOR =
            new Parcelable.Creator<AutofillValue>() {
                @Override public AutofillValue createFromParcel(Parcel in) {
                    return new AutofillValue(in);
                }
                @Override public AutofillValue[] newArray(int size) {
                    return new AutofillValue[size];
                }
            };
}
