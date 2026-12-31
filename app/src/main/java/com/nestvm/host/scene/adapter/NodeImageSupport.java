package com.nestvm.host.scene.adapter;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.drawable.Drawable;

import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneResource;
import com.nestvm.host.scene.paint.SceneBitmapCodec;

/** Bounded image decode for HOST_VIEW image adapters. */
final class NodeImageSupport {
    static Bitmap load(SceneAdapterEnvironment env, Context context,
                       SceneNode node) {
        if (node.guestImageResource != 0 && env != null) {
            final int guestRes = node.guestImageResource;
            return env.cachedBitmap("guest:" + guestRes, () -> {
                Drawable drawable = env.guestDrawable(context, guestRes);
                if (drawable == null) return null;
                int width = drawable.getIntrinsicWidth();
                int height = drawable.getIntrinsicHeight();
                if (width <= 0 || height <= 0) return null;
                Bitmap bitmap = Bitmap.createBitmap(width, height,
                        Bitmap.Config.ARGB_8888);
                android.graphics.Canvas canvas = new android.graphics.Canvas(bitmap);
                drawable.setBounds(0, 0, width, height);
                drawable.draw(canvas);
                return bitmap;
            });
        }
        if (node.imageResourceId != 0 && env != null) {
            final SceneResource resource = env.resource(node.imageResourceId);
            if (resource == null) return null;
            final long hash = resource.contentHash != 0
                    ? resource.contentHash
                    : (resource.bytesHash() & 0xFFFFFFFFL);
            final String key = "res:" + hash + ":" + resource.kind;
            return env.cachedBitmap(key, () -> decodeResource(resource));
        }
        return null;
    }

    private static Bitmap decodeResource(SceneResource resource) {
        if (resource == null) return null;
        Bitmap direct = SceneBitmapCodec.decodeDirect(resource);
        if (direct != null) return direct;
        if (com.nestvm.host.scene.codec.SceneResourcePayloads.ensure(resource)) {
            try {
                return SceneBitmapCodec.decode(resource);
            } finally {
                com.nestvm.host.scene.codec.SceneResourcePayloads.releaseTransient(resource);
            }
        }
        return null;
    }

    private NodeImageSupport() {
    }
}
