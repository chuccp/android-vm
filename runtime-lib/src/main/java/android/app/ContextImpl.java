package android.app;

import android.content.Context;

/**
 * VM 自己构造的叶子 Context（AOSP android.app.ContextImpl，@hide 同名面）。
 *
 * <p>Application.attachBaseContext / Activity.attach 的 base 必须是它，而不是一个
 * mBase 为 null 的 ContextWrapper：后者会让 getBaseContext()/getPackageName()/
 * getAssets() 全部回落成 null。能力面（包名/资源/主题/服务）由 Context ->
 * VmContext 承接，全部留在 guest，不经宿主 Context。
 */
public class ContextImpl extends Context {
    // AOSP ContextImpl.mPackageInfo (LoadedApk)：持有应用 ClassLoader，
    // 供反射替换（如动态模块 auto-init ClassLoader）读取/写回。
    public LoadedApk mPackageInfo = new LoadedApk();
    // AOSP 新版本别名（部分壳/框架按 mLoadedApk 查找同一 LoadedApk）
    public LoadedApk mLoadedApk = mPackageInfo;
    // AOSP ContextImpl.mOuterContext：指向所属外层 Context（Application/Activity），
    // 由 ContextImpl.setOuterContext 设置；壳代码经 JNI 读它定位顶层 Application。
    public Context mOuterContext;

    public ContextImpl() {
        super();
    }
}
