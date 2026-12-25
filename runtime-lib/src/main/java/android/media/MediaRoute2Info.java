package android.media;

import android.os.Parcel;
import android.os.Parcelable;

import java.util.List;

/**
 * Guest 侧 android.media.MediaRoute2Info（AOSP 公开类型补齐）。
 *
 * <p>能力边界：仅承载公开签名；VM 无媒体路由后端，不伪造路由数据。
 */
public final class MediaRoute2Info implements Parcelable {

    private final String mId;
    private final CharSequence mName;
    private final int mType;

    MediaRoute2Info(String id, CharSequence name, int type) {
        mId = id;
        mName = name;
        mType = type;
    }

    public String getId() {
        return mId;
    }

    public CharSequence getName() {
        return mName;
    }

    public int getType() {
        return mType;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(Parcel dest, int flags) {
        dest.writeString(mId);
        dest.writeCharSequence(mName);
        dest.writeInt(mType);
    }

    public static final Parcelable.Creator<MediaRoute2Info> CREATOR =
            new Parcelable.Creator<MediaRoute2Info>() {
                @Override
                public MediaRoute2Info createFromParcel(Parcel in) {
                    return new MediaRoute2Info(in.readString(), in.readCharSequence(), in.readInt());
                }

                @Override
                public MediaRoute2Info[] newArray(int size) {
                    return new MediaRoute2Info[size];
                }
            };
}