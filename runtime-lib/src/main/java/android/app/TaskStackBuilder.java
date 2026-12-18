package android.app;

/**
 * Guest 侧 android.app.TaskStackBuilder（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class TaskStackBuilder {

    public TaskStackBuilder() {
    }

    public static android.app.TaskStackBuilder create(android.content.Context a0) {
        return null;
    }

    public android.app.TaskStackBuilder addNextIntent(android.content.Intent a0) {
        return null;
    }

    public android.app.TaskStackBuilder addNextIntentWithParentStack(android.content.Intent a0) {
        return null;
    }

    public android.app.TaskStackBuilder addParentStack(android.app.Activity a0) {
        return null;
    }

    public android.app.TaskStackBuilder addParentStack(java.lang.Class a0) {
        return null;
    }

    public android.app.TaskStackBuilder addParentStack(android.content.ComponentName a0) {
        return null;
    }

    public int getIntentCount() {
        return 0;
    }

    public android.content.Intent editIntentAt(int a0) {
        return null;
    }

    public void startActivities() {
    }

    public void startActivities(android.os.Bundle a0) {
    }

    public android.app.PendingIntent getPendingIntent(int a0, int a1) {
        return null;
    }

    public android.app.PendingIntent getPendingIntent(int a0, int a1, android.os.Bundle a2) {
        return null;
    }

    public android.content.Intent[] getIntents() {
        return null;
    }
}
