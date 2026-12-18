package android.content.pm;

/**
 * Guest 侧 android.content.pm.LauncherApps（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class LauncherApps {

    public static final java.lang.String ACTION_CONFIRM_PIN_APPWIDGET = "android.content.pm.action.CONFIRM_PIN_APPWIDGET";
    public static final java.lang.String ACTION_CONFIRM_PIN_SHORTCUT = "android.content.pm.action.CONFIRM_PIN_SHORTCUT";
    public static final java.lang.String EXTRA_PIN_ITEM_REQUEST = "android.content.pm.extra.PIN_ITEM_REQUEST";

    public LauncherApps() {
    }

    public java.util.List getProfiles() {
        return null;
    }

    public java.util.List getActivityList(java.lang.String a0, android.os.UserHandle a1) {
        return null;
    }

    public android.content.pm.LauncherUserInfo getLauncherUserInfo(android.os.UserHandle a0) {
        return null;
    }

    public android.content.IntentSender getAppMarketActivityIntent(java.lang.String a0, android.os.UserHandle a1) {
        return null;
    }

    public java.util.List getPreInstalledSystemPackages(android.os.UserHandle a0) {
        return null;
    }

    public android.content.pm.LauncherActivityInfo resolveActivity(android.content.Intent a0, android.os.UserHandle a1) {
        return null;
    }

    public void startMainActivity(android.content.ComponentName a0, android.os.UserHandle a1, android.graphics.Rect a2, android.os.Bundle a3) {
    }

    public void startPackageInstallerSessionDetailsActivity(android.content.pm.PackageInstaller.SessionInfo a0, android.graphics.Rect a1, android.os.Bundle a2) {
    }

    public void startAppDetailsActivity(android.content.ComponentName a0, android.os.UserHandle a1, android.graphics.Rect a2, android.os.Bundle a3) {
    }

    public android.app.PendingIntent getShortcutIntent(java.lang.String a0, java.lang.String a1, android.os.Bundle a2, android.os.UserHandle a3) {
        return null;
    }

    public java.util.List getShortcutConfigActivityList(java.lang.String a0, android.os.UserHandle a1) {
        return null;
    }

    public android.content.IntentSender getShortcutConfigActivityIntent(android.content.pm.LauncherActivityInfo a0) {
        return null;
    }

    public boolean isPackageEnabled(java.lang.String a0, android.os.UserHandle a1) {
        return false;
    }

    public android.os.Bundle getSuspendedPackageLauncherExtras(java.lang.String a0, android.os.UserHandle a1) {
        return null;
    }

    public boolean shouldHideFromSuggestions(java.lang.String a0, android.os.UserHandle a1) {
        return false;
    }

    public android.content.pm.ApplicationInfo getApplicationInfo(java.lang.String a0, int a1, android.os.UserHandle a2) {
        return null;
    }

    public boolean isActivityEnabled(android.content.ComponentName a0, android.os.UserHandle a1) {
        return false;
    }

    public boolean hasShortcutHostPermission() {
        return false;
    }

    public java.util.List getShortcuts(android.content.pm.LauncherApps.ShortcutQuery a0, android.os.UserHandle a1) {
        return null;
    }

    public void pinShortcuts(java.lang.String a0, java.util.List a1, android.os.UserHandle a2) {
    }

    public android.graphics.drawable.Drawable getShortcutIconDrawable(android.content.pm.ShortcutInfo a0, int a1) {
        return null;
    }

    public android.graphics.drawable.Drawable getShortcutBadgedIconDrawable(android.content.pm.ShortcutInfo a0, int a1) {
        return null;
    }

    public void startShortcut(java.lang.String a0, java.lang.String a1, android.graphics.Rect a2, android.os.Bundle a3, android.os.UserHandle a4) {
    }

    public void startShortcut(android.content.pm.ShortcutInfo a0, android.graphics.Rect a1, android.os.Bundle a2) {
    }

    public void registerCallback(android.content.pm.LauncherApps.Callback a0) {
    }

    public void registerCallback(android.content.pm.LauncherApps.Callback a0, android.os.Handler a1) {
    }

    public void unregisterCallback(android.content.pm.LauncherApps.Callback a0) {
    }

    public void setArchiveCompatibility(android.content.pm.LauncherApps.ArchiveCompatibilityParams a0) {
    }

    public void registerPackageInstallerSessionCallback(java.util.concurrent.Executor a0, android.content.pm.PackageInstaller.SessionCallback a1) {
    }

    public void unregisterPackageInstallerSessionCallback(android.content.pm.PackageInstaller.SessionCallback a0) {
    }

    public java.util.List getAllPackageInstallerSessions() {
        return null;
    }

    public android.content.pm.LauncherApps.PinItemRequest getPinItemRequest(android.content.Intent a0) {
        return null;
    }

    public class ArchiveCompatibilityParams {

        public ArchiveCompatibilityParams() {
        }

        public void setEnableIconOverlay(boolean a0) {
        }

        public void setEnableUnarchivalConfirmation(boolean a0) {
        }
    }

    public class Callback {

        public Callback() {
        }

        public void onPackageRemoved(java.lang.String a0, android.os.UserHandle a1) {
        }

        public void onPackageAdded(java.lang.String a0, android.os.UserHandle a1) {
        }

        public void onPackageChanged(java.lang.String a0, android.os.UserHandle a1) {
        }

        public void onPackagesAvailable(java.lang.String[] a0, android.os.UserHandle a1, boolean a2) {
        }

        public void onPackagesUnavailable(java.lang.String[] a0, android.os.UserHandle a1, boolean a2) {
        }

        public void onPackagesSuspended(java.lang.String[] a0, android.os.UserHandle a1) {
        }

        public void onPackagesSuspended(java.lang.String[] a0, android.os.UserHandle a1, android.os.Bundle a2) {
        }

        public void onPackagesUnsuspended(java.lang.String[] a0, android.os.UserHandle a1) {
        }

        public void onShortcutsChanged(java.lang.String a0, java.util.List a1, android.os.UserHandle a2) {
        }

        public void onPackageLoadingProgressChanged(java.lang.String a0, android.os.UserHandle a1, float a2) {
        }
    }

    public final class PinItemRequest implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;
        public static final int REQUEST_TYPE_APPWIDGET = 2;
        public static final int REQUEST_TYPE_SHORTCUT = 1;

        public PinItemRequest() {
        }

        public int getRequestType() {
            return 0;
        }

        public android.content.pm.ShortcutInfo getShortcutInfo() {
            return null;
        }

        public android.appwidget.AppWidgetProviderInfo getAppWidgetProviderInfo(android.content.Context a0) {
            return null;
        }

        public android.os.Bundle getExtras() {
            return null;
        }

        public boolean isValid() {
            return false;
        }

        public boolean accept(android.os.Bundle a0) {
            return false;
        }

        public boolean accept() {
            return false;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public int describeContents() {
            return 0;
        }
    }

    public class ShortcutQuery {

        public static final int FLAG_GET_KEY_FIELDS_ONLY = 4;
        public static final int FLAG_MATCH_CACHED = 16;
        public static final int FLAG_MATCH_DYNAMIC = 1;
        public static final int FLAG_MATCH_MANIFEST = 8;
        public static final int FLAG_MATCH_PINNED = 2;
        public static final int FLAG_MATCH_PINNED_BY_ANY_LAUNCHER = 1024;

        public ShortcutQuery() {
        }

        public android.content.pm.LauncherApps.ShortcutQuery setChangedSince(long a0) {
            return null;
        }

        public android.content.pm.LauncherApps.ShortcutQuery setPackage(java.lang.String a0) {
            return null;
        }

        public android.content.pm.LauncherApps.ShortcutQuery setShortcutIds(java.util.List a0) {
            return null;
        }

        public android.content.pm.LauncherApps.ShortcutQuery setLocusIds(java.util.List a0) {
            return null;
        }

        public android.content.pm.LauncherApps.ShortcutQuery setActivity(android.content.ComponentName a0) {
            return null;
        }

        public android.content.pm.LauncherApps.ShortcutQuery setQueryFlags(int a0) {
            return null;
        }
    }
}
