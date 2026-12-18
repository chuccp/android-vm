package android.app;

/**
 * Guest 侧 android.app.AppComponentFactory（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AppComponentFactory {

    public AppComponentFactory() {
    }

    public java.lang.ClassLoader instantiateClassLoader(java.lang.ClassLoader a0, android.content.pm.ApplicationInfo a1) {
        return null;
    }

    public android.app.Application instantiateApplication(java.lang.ClassLoader a0, java.lang.String a1) {
        return null;
    }

    public android.app.Activity instantiateActivity(java.lang.ClassLoader a0, java.lang.String a1, android.content.Intent a2) {
        return null;
    }

    public android.content.BroadcastReceiver instantiateReceiver(java.lang.ClassLoader a0, java.lang.String a1, android.content.Intent a2) {
        return null;
    }

    public android.app.Service instantiateService(java.lang.ClassLoader a0, java.lang.String a1, android.content.Intent a2) {
        return null;
    }

    public android.content.ContentProvider instantiateProvider(java.lang.ClassLoader a0, java.lang.String a1) {
        return null;
    }
}
