package com.nestvm.host.scene;

import android.content.Context;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.content.res.loader.ResourcesLoader;
import android.content.res.loader.ResourcesProvider;
import android.graphics.drawable.Drawable;
import android.os.ParcelFileDescriptor;
import android.util.DisplayMetrics;
import android.util.Log;

import java.io.File;
import java.util.HashMap;
import java.util.Map;

/**
 * guest APK 资源 drawable 装载器（桥接出画：XML vector / bitmap / layer-list）。
 *
 * <p>VM 在 Resources.getDrawable 时登记 drawable -> resId，桥接快照把该 resId 投影到
 * 宿主的 ImageView 节点。宿主用公开 API 30+ 的 ResourcesProvider/ResourcesLoader
 * 把 guest APK 的资源表挂到独立 Resources 上，再按 resId 装载真实 Drawable
 * （Framework 的 VectorDrawable/BitmapDrawable 光栅化，不依赖 VM 的 Canvas 缝）。
 *
 * <p>资源 id 与宿主可能同段（都为 0x7f），但 provider 先于 base 资源表查询；
 * 只要宿主自身没有同 id 条目（通常远小于 guest 的 0x7f08xxxx 段），即可命中
 * guest 资源。
 */
public final class ApkDrawableLoader {
    private static final String TAG = "NestVmDrawableHost";

    private final Context context;
    private final String apkPath;
    private Resources resources;
    private ParcelFileDescriptor pfd;
    private ResourcesProvider provider;
    private final Map<Integer, Drawable.ConstantState> cache = new HashMap<>();
    private boolean failed;

    public ApkDrawableLoader(Context context, String apkPath) {
        this.context = context.getApplicationContext();
        this.apkPath = apkPath;
    }

    public Drawable load(int resId) {
        if (resId == 0 || failed) return null;
        Drawable.ConstantState cached = cache.get(resId);
        if (cached != null) {
            try {
                Drawable clone = cached.newDrawable(resources);
                if (clone != null) return clone.mutate();
            } catch (Throwable ignored) {
            }
        }
        ensureResources();
        if (resources == null) return null;
        try {
            Drawable d = resources.getDrawable(resId, context.getTheme());
            if (d != null) {
                // 与 Resources.getDrawable 语义一致：不同 View 不能共享同一个
                // Drawable 实例（bounds/callback/state 会互相覆盖）；只缓存
                // ConstantState，每个调用点克隆独立实例。
                Drawable.ConstantState state = d.getConstantState();
                if (state != null) cache.put(resId, state);
                if (state != null) {
                    try {
                        Drawable copy = state.newDrawable(resources);
                        if (copy != null) d = copy.mutate();
                    } catch (Throwable ignored) {
                    }
                }
                return d;
            }
            return null;
        } catch (Throwable t) {
            Log.w(TAG, "load 0x" + Integer.toHexString(resId) + " failed: " + t);
            return null;
        }
    }

    private void ensureResources() {
        if (resources != null || failed) return;
        Resources hostRes = context.getResources();
        DisplayMetrics dm = new DisplayMetrics();
        dm.setTo(hostRes.getDisplayMetrics());
        Configuration cfg = new Configuration(hostRes.getConfiguration());
        // 先走隐藏 API addAssetPath：guest APK 是完整安装包，AssetManager 直接挂表
        // 最稳且不会产生 ResourcesProvider.loadFromTable 的失败异常/堆栈。
        try {
            Resources amResources = resourcesFromAddAssetPath(dm, cfg);
            if (amResources != null) {
                resources = amResources;
                return;
            }
        } catch (Throwable ignored) {
        }
        // 兜底公开 API：ResourcesProvider 直接挂 guest APK 资源表。
        try {
            pfd = ParcelFileDescriptor.open(new File(apkPath),
                    ParcelFileDescriptor.MODE_READ_ONLY);
            provider = ResourcesProvider.loadFromTable(pfd, null);
            ResourcesLoader loader = new ResourcesLoader();
            loader.addProvider(provider);
            resources = new Resources(context.getAssets(), dm, cfg);
            resources.addLoaders(loader);
            return;
        } catch (Throwable t) {
            Log.w(TAG, "ResourcesProvider load failed: " + t);
            closeQuietly();
        }
        failed = true;
    }

    private Resources resourcesFromAddAssetPath(DisplayMetrics dm, Configuration cfg) {
        Class<?> amc;
        java.lang.reflect.Constructor<?> ctor;
        java.lang.reflect.Method add;
        try {
            amc = Class.forName("android.content.res.AssetManager");
            ctor = amc.getDeclaredConstructor();
            ctor.setAccessible(true);
            add = amc.getDeclaredMethod("addAssetPath", String.class);
            add.setAccessible(true);
        } catch (Throwable t) {
            return null;
        }
        try {
            android.content.res.AssetManager am =
                    (android.content.res.AssetManager) ctor.newInstance();
            Object cookie = add.invoke(am, apkPath);
            if (cookie instanceof Integer && (Integer) cookie == 0) {
                return null;
            }
            return new Resources(am, dm, cfg);
        } catch (Throwable t) {
            return null;
        }
    }

    private void closeQuietly() {
        try {
            if (pfd != null) pfd.close();
        } catch (Throwable ignored) {
        }
        pfd = null;
    }

    public void close() {
        cache.clear();
        resources = null;
        provider = null;
        closeQuietly();
    }
}
