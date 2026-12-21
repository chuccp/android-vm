package android.content.pm;

/**
 * Guest 侧 android.content.pm.ConfigurationInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ConfigurationInfo implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int GL_ES_VERSION_UNDEFINED = 0;
    public static final int INPUT_FEATURE_FIVE_WAY_NAV = 2;
    public static final int INPUT_FEATURE_HARD_KEYBOARD = 1;
    public int reqGlEsVersion = 0;
    public int reqInputFeatures = 0;
    public int reqKeyboardType = 0;
    public int reqNavigation = 0;
    public int reqTouchScreen = 0;

    public ConfigurationInfo() {
    }

    public ConfigurationInfo(android.content.pm.ConfigurationInfo a0) {
        if (a0 != null) {
            reqGlEsVersion = a0.reqGlEsVersion;
            reqInputFeatures = a0.reqInputFeatures;
            reqKeyboardType = a0.reqKeyboardType;
            reqNavigation = a0.reqNavigation;
            reqTouchScreen = a0.reqTouchScreen;
        }
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public java.lang.String getGlEsVersion() {
        int major = (reqGlEsVersion & 0xffff0000) >> 16;
        int minor = reqGlEsVersion & 0xffff;
        return major + "." + minor;
    }
}
