package android.telephony;

/**
 * Guest 侧 android.telephony.VisualVoicemailSmsFilterSettings（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class VisualVoicemailSmsFilterSettings implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int DESTINATION_PORT_ANY = -1;
    public static final int DESTINATION_PORT_DATA_SMS = -2;
    public java.lang.String clientPrefix = null;
    public int destinationPort = 0;
    public java.util.List originatingNumbers = null;

    public VisualVoicemailSmsFilterSettings() {
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public java.lang.String toString() {
        return null;
    }

    public class Builder {

        public Builder() {
        }

        public android.telephony.VisualVoicemailSmsFilterSettings build() {
            return null;
        }

        public android.telephony.VisualVoicemailSmsFilterSettings.Builder setClientPrefix(java.lang.String a0) {
            return null;
        }

        public android.telephony.VisualVoicemailSmsFilterSettings.Builder setOriginatingNumbers(java.util.List a0) {
            return null;
        }

        public android.telephony.VisualVoicemailSmsFilterSettings.Builder setDestinationPort(int a0) {
            return null;
        }
    }
}
