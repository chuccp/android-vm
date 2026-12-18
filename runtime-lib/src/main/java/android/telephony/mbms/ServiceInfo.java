package android.telephony.mbms;

/**
 * Guest 侧 android.telephony.mbms.ServiceInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ServiceInfo {

    public ServiceInfo() {
    }

    public java.lang.CharSequence getNameForLocale(java.util.Locale a0) {
        return null;
    }

    public java.util.Set getNamedContentLocales() {
        return null;
    }

    public java.lang.String getServiceClassName() {
        return null;
    }

    public java.util.List getLocales() {
        return null;
    }

    public java.lang.String getServiceId() {
        return null;
    }

    public java.util.Date getSessionStartTime() {
        return null;
    }

    public java.util.Date getSessionEndTime() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }
}
