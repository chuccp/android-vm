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
        // AOSP ImageView/ImageButton 从 Drawable 出画：资源密度、state/tint、
        // vector/shape/selector 都按设备配置解析。优先用 guest APK 资源表装载
        // 真实 Drawable（宿主 Resources 已按当前 DisplayMetrics 做密度换算）；
        // 只有资源表不可用或该节点没有资源 id（如网络图片像素）时才回落到
        // VM 直接下发的编码字节/像素。
        if (node.guestImageResource != 0 && env != null) {
            Drawable drawable = env.guestDrawable(context, node.guestImageResource);
            if (drawable != null) {
                int width = drawable.getIntrinsicWidth();
                int height = drawable.getIntrinsicHeight();
                if (width > 0 && height > 0) {
                    Bitmap bitmap = Bitmap.createBitmap(width, height,
                            Bitmap.Config.ARGB_8888);
                    android.graphics.Canvas canvas = new android.graphics.Canvas(bitmap);
                    drawable.setBounds(0, 0, width, height);
                    drawable.draw(canvas);
                    return bitmap;
                }
            }
        }
        if (node.imageResourceId != 0) {
            SceneResource resource = env.resource(node.imageResourceId);
            Bitmap direct = SceneBitmapCodec.decodeDirect(resource);
            if (direct != null) return direct;
            if (com.nestvm.host.scene.codec.SceneResourcePayloads.ensure(resource)) {
                try {
                    Bitmap bitmap = SceneBitmapCodec.decode(resource);
                    if (bitmap != null) return bitmap;
                } finally {
                    com.nestvm.host.scene.codec.SceneResourcePayloads.releaseTransient(resource);
                }
            }
        }
        return null;
    }

    private NodeImageSupport() {
    }
}
