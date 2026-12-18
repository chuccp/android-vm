package android.text.style;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.net.Uri;

/**
 * AOSP android.text.style.ImageSpan：图片 span。
 *
 * <p>Drawable/Bitmap 构造照常生效；Uri/String 构造保留 AOSP 签名与 {@link #getSource()}，
 * 但本 VM 没有图片解码器侧的资源解析面，{@link #getDrawable()} 在无法解析时返回 null
 * （区间留空），不伪造位图。
 */
public class ImageSpan extends DynamicDrawableSpan {

    private final Drawable mDrawable;
    private final String mSource;
    private final Uri mUri;

    public ImageSpan(Drawable d) {
        this(d, ALIGN_BOTTOM);
    }

    public ImageSpan(Drawable d, int verticalAlignment) {
        super(verticalAlignment);
        mDrawable = d;
        mSource = null;
        mUri = null;
    }

    public ImageSpan(Context context, Bitmap b) {
        this(context, b, ALIGN_BOTTOM);
    }

    public ImageSpan(Context context, Bitmap b, int verticalAlignment) {
        super(verticalAlignment);
        mDrawable = b != null ? new BitmapDrawable(context != null ? context.getResources() : null, b) : null;
        mSource = null;
        mUri = null;
    }

    public ImageSpan(Context context, Uri uri) {
        this(context, uri, ALIGN_BOTTOM);
    }

    public ImageSpan(Context context, Uri uri, int verticalAlignment) {
        super(verticalAlignment);
        mDrawable = null;
        mSource = uri != null ? uri.toString() : null;
        mUri = uri;
    }

    public ImageSpan(String source) {
        this(source, ALIGN_BOTTOM);
    }

    public ImageSpan(String source, int verticalAlignment) {
        super(verticalAlignment);
        mDrawable = null;
        mSource = source;
        mUri = null;
    }

    public String getSource() {
        return mSource;
    }

    @Override
    public Drawable getDrawable() {
        return mDrawable;
    }
}
