package android.app;

/**
 * Guest 侧 android.app.ActivityOptions（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ActivityOptions {

    public static final java.lang.String EXTRA_USAGE_TIME_REPORT = "android.activity.usage_time";
    public static final java.lang.String EXTRA_USAGE_TIME_REPORT_PACKAGES = "android.usage_time_packages";
    public static final int MODE_BACKGROUND_ACTIVITY_START_ALLOWED = 1;
    public static final int MODE_BACKGROUND_ACTIVITY_START_DENIED = 2;
    public static final int MODE_BACKGROUND_ACTIVITY_START_SYSTEM_DEFINED = 0;

    public ActivityOptions() {
    }

    public static android.app.ActivityOptions makeCustomAnimation(android.content.Context a0, int a1, int a2) {
        return null;
    }

    public static android.app.ActivityOptions makeCustomAnimation(android.content.Context a0, int a1, int a2, int a3) {
        return null;
    }

    public static android.app.ActivityOptions makeScaleUpAnimation(android.view.View a0, int a1, int a2, int a3, int a4) {
        return null;
    }

    public static android.app.ActivityOptions makeClipRevealAnimation(android.view.View a0, int a1, int a2, int a3, int a4) {
        return null;
    }

    public static android.app.ActivityOptions makeThumbnailScaleUpAnimation(android.view.View a0, android.graphics.Bitmap a1, int a2, int a3) {
        return null;
    }

    public static android.app.ActivityOptions makeSceneTransitionAnimation(android.app.Activity a0, android.view.View a1, java.lang.String a2) {
        return null;
    }

    public static android.app.ActivityOptions makeSceneTransitionAnimation(android.app.Activity a0, android.util.Pair[] a1) {
        return null;
    }

    public static android.app.ActivityOptions makeTaskLaunchBehind() {
        return null;
    }

    public static android.app.ActivityOptions makeBasic() {
        return null;
    }

    public static android.app.ActivityOptions makeLaunchIntoPip(android.app.PictureInPictureParams a0) {
        return null;
    }

    public android.app.ActivityOptions setLaunchBounds(android.graphics.Rect a0) {
        return null;
    }

    public android.graphics.Rect getLaunchBounds() {
        return null;
    }

    public boolean getLockTaskMode() {
        return false;
    }

    public boolean isShareIdentityEnabled() {
        return false;
    }

    public int getSplashScreenStyle() {
        return 0;
    }

    public android.app.ActivityOptions setSplashScreenStyle(int a0) {
        return null;
    }

    public android.app.ActivityOptions setLockTaskEnabled(boolean a0) {
        return null;
    }

    public android.app.ActivityOptions setShareIdentityEnabled(boolean a0) {
        return null;
    }

    public int getLaunchDisplayId() {
        return 0;
    }

    public android.app.ActivityOptions setLaunchDisplayId(int a0) {
        return null;
    }

    public android.app.ActivityOptions setPendingIntentCreatorBackgroundActivityStartMode(int a0) {
        return null;
    }

    public int getPendingIntentCreatorBackgroundActivityStartMode() {
        return 0;
    }

    public void update(android.app.ActivityOptions a0) {
    }

    public android.os.Bundle toBundle() {
        return null;
    }

    public void requestUsageTimeReport(android.app.PendingIntent a0) {
    }

    public android.app.ActivityOptions setAppVerificationBundle(android.os.Bundle a0) {
        return null;
    }

    public android.app.ActivityOptions setPendingIntentBackgroundActivityStartMode(int a0) {
        return null;
    }

    public int getPendingIntentBackgroundActivityStartMode() {
        return 0;
    }

    public void setPendingIntentBackgroundActivityLaunchAllowed(boolean a0) {
    }

    public boolean isPendingIntentBackgroundActivityLaunchAllowed() {
        return false;
    }

    public java.lang.String toString() {
        return null;
    }
}
