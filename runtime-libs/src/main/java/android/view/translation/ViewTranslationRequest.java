package android.view.translation;

import android.os.Parcel;
import android.os.Parcelable;

public final class ViewTranslationRequest implements Parcelable {
    public static final String ID_TEXT = "android:text";

    public ViewTranslationRequest() {
    }

    @Override
    public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
    }

    public static final Parcelable.Creator<ViewTranslationRequest> CREATOR =
            new Parcelable.Creator<ViewTranslationRequest>() {
                @Override
                public ViewTranslationRequest createFromParcel(Parcel source) {
                    return new ViewTranslationRequest();
                }

                @Override
                public ViewTranslationRequest[] newArray(int size) {
                    return new ViewTranslationRequest[size];
                }
            };
}
