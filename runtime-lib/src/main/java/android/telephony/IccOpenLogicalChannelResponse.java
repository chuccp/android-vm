package android.telephony;

/**
 * Guest 侧 android.telephony.IccOpenLogicalChannelResponse（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class IccOpenLogicalChannelResponse implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int INVALID_CHANNEL = -1;
    public static final int STATUS_MISSING_RESOURCE = 2;
    public static final int STATUS_NO_ERROR = 1;
    public static final int STATUS_NO_SUCH_ELEMENT = 3;
    public static final int STATUS_UNKNOWN_ERROR = 4;

    public IccOpenLogicalChannelResponse() {
    }

    public int getChannel() {
        return 0;
    }

    public int getStatus() {
        return 0;
    }

    public byte[] getSelectResponse() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public java.lang.String toString() {
        return null;
    }
}
