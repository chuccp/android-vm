package com.nestvm.host.scene.adapter;

import android.graphics.drawable.Drawable;

import com.nestvm.host.scene.ApkDrawableLoader;
import com.nestvm.host.scene.model.SceneResource;
import com.nestvm.host.scene.model.SceneStore;

import java.util.function.Supplier;

/** Read-only Scene resource/compatibility services for host adapters. */
public final class SceneAdapterEnvironment {
    private final SceneStore store;
    private final Supplier<String> apkPath;
    private ApkDrawableLoader drawableLoader;
    private String loaderPath;

    public SceneAdapterEnvironment(SceneStore store, Supplier<String> apkPath) {
        this.store = store;
        this.apkPath = apkPath;
    }

    public SceneResource resource(int resourceId) {
        return store.index().resource(resourceId);
    }

    public String apkPath() {
        String path = apkPath == null ? null : apkPath.get();
        return path == null ? "" : path;
    }

    public Drawable guestDrawable(android.content.Context context, int resourceId) {
        if (resourceId == 0) return null;
        String path = apkPath == null ? null : apkPath.get();
        if (path == null || path.isEmpty()) return null;
        if (drawableLoader == null || !path.equals(loaderPath)) {
            if (drawableLoader != null) drawableLoader.close();
            drawableLoader = new ApkDrawableLoader(context, path);
            loaderPath = path;
        }
        return drawableLoader.load(resourceId);
    }

    public void close() {
        if (drawableLoader != null) {
            drawableLoader.close();
            drawableLoader = null;
            loaderPath = null;
        }
    }
}
