package android.view;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.SurfaceTexture;
import android.util.AttributeSet;

/** TextureView with a live SurfaceTexture and content-on-demand bitmap semantics. */
public class TextureView extends View {
    public interface SurfaceTextureListener {
        void onSurfaceTextureAvailable(SurfaceTexture surface, int width, int height);
        void onSurfaceTextureSizeChanged(SurfaceTexture surface, int width, int height);
        boolean onSurfaceTextureDestroyed(SurfaceTexture surface);
        void onSurfaceTextureUpdated(SurfaceTexture surface);
    }

    private SurfaceTextureListener mListener;
    private SurfaceTexture mSurface;
    private final Matrix mTransform = new Matrix();
    private boolean mOpaque = true;
    private boolean mAttached;
    private int mSurfaceWidth;
    private int mSurfaceHeight;

    public TextureView(Context context) { this(context, null); }
    public TextureView(Context context, AttributeSet attrs) { this(context, attrs, 0); }
    public TextureView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        mSurface = new SurfaceTexture(0);
        mSurface.setOnFrameAvailableListener(new SurfaceTexture.OnFrameAvailableListener() {
            @Override public void onFrameAvailable(SurfaceTexture surfaceTexture) {
                invalidate();
                if (mListener != null) mListener.onSurfaceTextureUpdated(surfaceTexture);
            }
        });
    }

    public void setSurfaceTextureListener(SurfaceTextureListener listener) {
        mListener = listener;
        if (mAttached && listener != null && isAvailable()) {
            listener.onSurfaceTextureAvailable(mSurface, getWidth(), getHeight());
        }
    }
    public SurfaceTextureListener getSurfaceTextureListener() { return mListener; }
    public SurfaceTexture getSurfaceTexture() { return mSurface; }
    public void setSurfaceTexture(SurfaceTexture surfaceTexture) {
        if (surfaceTexture == null) throw new NullPointerException("surfaceTexture");
        if (mSurface == surfaceTexture) return;
        SurfaceTexture old = mSurface;
        mSurface = surfaceTexture;
        if (mListener != null && old != null) mListener.onSurfaceTextureDestroyed(old);
        configureSurfaceSize();
        if (mAttached && mListener != null) {
            mListener.onSurfaceTextureAvailable(mSurface, getWidth(), getHeight());
        }
        invalidate();
    }
    public boolean isAvailable() { return mSurface != null && !mSurface.isReleased(); }
    public void setOpaque(boolean opaque) { mOpaque = opaque; }
    public boolean isOpaque() { return mOpaque; }

    public Bitmap getBitmap(Bitmap bitmap) {
        if (!isAvailable()) return null;
        Bitmap source = mSurface.getBitmap();
        if (bitmap == null) bitmap = Bitmap.createBitmap(source.getWidth(),
                source.getHeight(), Bitmap.Config.ARGB_8888);
        new Canvas(bitmap).drawBitmap(source, 0f, 0f, null);
        return bitmap;
    }
    public Bitmap getBitmap() { return getBitmap(null); }
    public Matrix getTransform(Matrix transform) {
        Matrix target = transform == null ? new Matrix() : transform;
        target.set(mTransform);
        return target;
    }
    public void setTransform(Matrix transform) {
        mTransform.set(transform == null ? new Matrix() : transform);
        invalidate();
    }
    public void updateSurfaceTexture() {
        if (mSurface != null) mSurface.updateTexImage();
    }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        mAttached = true;
        configureSurfaceSize();
        if (mListener != null && isAvailable()) {
            mListener.onSurfaceTextureAvailable(mSurface, getWidth(), getHeight());
        }
    }

    @Override protected void onDetachedFromWindow() {
        mAttached = false;
        if (mListener != null && mSurface != null) {
            if (mListener.onSurfaceTextureDestroyed(mSurface)) mSurface.release();
        }
        super.onDetachedFromWindow();
    }

    @Override protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        configureSurfaceSize();
        if (mListener != null && isAvailable()) {
            mListener.onSurfaceTextureSizeChanged(mSurface, w, h);
        }
    }

    private void configureSurfaceSize() {
        int w = Math.max(1, getWidth());
        int h = Math.max(1, getHeight());
        if (w == mSurfaceWidth && h == mSurfaceHeight) return;
        mSurfaceWidth = w;
        mSurfaceHeight = h;
        if (mSurface != null) mSurface.setDefaultBufferSize(w, h);
    }

    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (!isAvailable()) return;
        Bitmap bitmap = mSurface.getBitmap();
        if (bitmap == null) return;
        int saved = canvas.save();
        canvas.concat(mTransform);
        if (mOpaque) canvas.drawBitmap(bitmap, 0f, 0f, null);
        else canvas.drawBitmap(bitmap, 0f, 0f, null);
        canvas.restoreToCount(saved);
    }
}
