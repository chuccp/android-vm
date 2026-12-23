package android.content;

import android.content.res.AssetManager;
import android.content.res.Resources;

/** Guest-owned base wrapper used by Activity and themed contexts. */
public class ContextWrapper extends Context {
    private Context mBase;

    public ContextWrapper() {
    }

    public ContextWrapper(Context base) {
        mBase = base;
    }

    protected void attachBaseContext(Context base) {
        mBase = base;
    }

    public Context getBaseContext() {
        return mBase;
    }

    @Override
    public Context getApplicationContext() {
        return mBase == null ? this : mBase.getApplicationContext();
    }

    @Override
    public String getPackageName() {
        return mBase == null ? null : mBase.getPackageName();
    }

    @Override
    public Resources getResources() {
        // AOSP ContextWrapper：资源面完全委托给 base context（Activity 的 base
        // 是应用 ContextImpl 同构体）。缺失此覆写时该类会落到 api_stubs 的
        // 默认空实现，getResources() 返回 null，guest 侧
        // getResources().getDisplayMetrics() 直接 NPE。
        return mBase == null ? super.getResources() : mBase.getResources();
    }

    @Override
    public AssetManager getAssets() {
        return mBase == null ? null : mBase.getAssets();
    }

    @Override
    public Object getSystemService(String name) {
        return mBase == null
                ? super.getSystemService(name)
                : mBase.getSystemService(name);
    }

    @Override
    public void startActivity(Intent intent) {
        android.util.Log.i("NestVmCtxDbg", "CW.startActivity cls=" + getClass().getName()
                + " base=" + (mBase == null ? "null" : mBase.getClass().getName()));
        if (mBase == null) {
            throw new IllegalStateException("base context is null");
        }
        mBase.startActivity(intent);
    }
}
