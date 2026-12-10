package android.content;

import android.content.res.AssetManager;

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
        if (mBase == null) {
            throw new IllegalStateException("base context is null");
        }
        mBase.startActivity(intent);
    }
}
