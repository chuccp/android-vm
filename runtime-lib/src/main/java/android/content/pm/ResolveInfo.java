package android.content.pm;

/**
 * Guest 侧 android.content.pm.ResolveInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ResolveInfo implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public android.content.pm.ActivityInfo activityInfo = null;
    public android.content.IntentFilter filter = null;
    public int icon = 0;
    public boolean isDefault = false;
    public boolean isInstantAppAvailable = false;
    public int labelRes = 0;
    public int match = 0;
    public java.lang.CharSequence nonLocalizedLabel = null;
    public int preferredOrder = 0;
    public int priority = 0;
    public android.content.pm.ProviderInfo providerInfo = null;
    public java.lang.String resolvePackageName = null;
    public android.content.pm.ServiceInfo serviceInfo = null;
    public int specificIndex = 0;

    public ResolveInfo() {
    }

    public ResolveInfo(android.content.pm.ResolveInfo a0) {
    }

    public java.lang.CharSequence loadLabel(android.content.pm.PackageManager a0) {
        return null;
    }

    public android.graphics.drawable.Drawable loadIcon(android.content.pm.PackageManager a0) {
        return null;
    }

    public int getIconResource() {
        return 0;
    }

    public void dump(android.util.Printer a0, java.lang.String a1) {
    }

    public boolean isCrossProfileIntentForwarderActivity() {
        return false;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public class DisplayNameComparator implements java.util.Comparator<android.content.pm.ResolveInfo> {

        public DisplayNameComparator() {
        }

        public DisplayNameComparator(android.content.pm.PackageManager a0) {
        }

        public int compare(android.content.pm.ResolveInfo a0, android.content.pm.ResolveInfo a1) {
            return 0;
        }
    }
}
