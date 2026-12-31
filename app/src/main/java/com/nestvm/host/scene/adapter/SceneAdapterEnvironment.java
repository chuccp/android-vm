package com.nestvm.host.scene.adapter;

import android.graphics.Bitmap;
import android.graphics.drawable.Drawable;

import com.nestvm.host.scene.ApkDrawableLoader;
import com.nestvm.host.scene.model.SceneResource;
import com.nestvm.host.scene.model.SceneStore;

import java.util.HashMap;
import java.util.Map;
import java.util.function.Supplier;

/** Read-only Scene resource/compatibility services for host adapters. */
public final class SceneAdapterEnvironment {
    private final SceneStore store;
    private final Supplier<String> apkPath;
    private ApkDrawableLoader drawableLoader;
    private String loaderPath;
    // HOST_VIEW 图片节点共享的解码结果：按资源内容哈希缓存，同一张大图在
    // 多个节点/多次更新之间只解码、只占一份像素；会话收尾统一 recycle。
    private final Map<String, Bitmap> imageBitmaps = new HashMap<>();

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

    public Bitmap cachedBitmap(String key, Supplier<Bitmap> loader) {
        Bitmap cached = imageBitmaps.get(key);
        if (cached != null && !cached.isRecycled()) return cached;
        Bitmap created = loader.get();
        if (created != null) imageBitmaps.put(key, created);
        return created;
    }

    public void close() {
        for (Bitmap bitmap : imageBitmaps.values()) {
            if (bitmap != null && !bitmap.isRecycled()) bitmap.recycle();
        }
        imageBitmaps.clear();
        if (drawableLoader != null) {
            drawableLoader.close();
            drawableLoader = null;
            loaderPath = null;
        }
    }
}
