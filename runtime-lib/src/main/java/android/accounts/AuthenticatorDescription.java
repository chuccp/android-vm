package android.accounts;

import android.os.Parcel;
import android.os.Parcelable;

public class AuthenticatorDescription implements Parcelable {
    public final String type;
    public final int labelId;
    public final int iconId;
    public final int smallIconId;
    public final int accountPreferencesId;
    public final String packageName;

    public AuthenticatorDescription(String type, String packageName, int labelId, int iconId,
            int smallIconId, int accountPreferencesId) {
        this.type = type;
        this.packageName = packageName;
        this.labelId = labelId;
        this.iconId = iconId;
        this.smallIconId = smallIconId;
        this.accountPreferencesId = accountPreferencesId;
    }

    public static AuthenticatorDescription newKey(String key) {
        return new AuthenticatorDescription(key, null, 0, 0, 0, 0);
    }

    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) {
        dest.writeString(type);
        dest.writeString(packageName);
        dest.writeInt(labelId);
        dest.writeInt(iconId);
        dest.writeInt(smallIconId);
        dest.writeInt(accountPreferencesId);
    }
    public static final Creator<AuthenticatorDescription> CREATOR =
            new Creator<AuthenticatorDescription>() {
        @Override public AuthenticatorDescription createFromParcel(Parcel source) {
            return new AuthenticatorDescription(source.readString(), source.readString(),
                    source.readInt(), source.readInt(), source.readInt(), source.readInt());
        }
        @Override public AuthenticatorDescription[] newArray(int size) {
            return new AuthenticatorDescription[size];
        }
    };
}
