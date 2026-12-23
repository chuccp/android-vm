package com.nestvm.host.scene.adapter;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.Drawable;

import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneResource;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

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
            Bitmap bitmap = decode(resource);
            if (bitmap != null) return bitmap;
        }
        return null;
    }

    static Bitmap decode(SceneResource resource) {
        if (resource == null || resource.bytes == null) return null;
        if (resource.kind == 3) {
            return BitmapFactory.decodeByteArray(
                    resource.bytes, 0, resource.bytes.length);
        }
        if (resource.kind != 2 || resource.bytes.length < 8) return null;
        ByteBuffer in = ByteBuffer.wrap(resource.bytes).order(ByteOrder.LITTLE_ENDIAN);
        int width = in.getInt();
        int height = in.getInt();
        if (width <= 0 || height <= 0
                || (long) width * height > 16_777_216L) {
            return null;
        }
        int count = width * height;
        if (in.remaining() < count * 4L) return null;
        int[] pixels = new int[count];
        for (int i = 0; i < count; i++) pixels[i] = in.getInt();
        Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        bitmap.setPixels(pixels, 0, width, 0, 0, width, height);
        return bitmap;
    }

    private NodeImageSupport() {
    }
}
