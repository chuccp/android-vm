package android.graphics;

import android.os.Handler;
import android.os.Looper;

/** CPU-backed SurfaceTexture with frame callbacks and buffer-size semantics. */
public class SurfaceTexture {
    public interface OnFrameAvailableListener {
        void onFrameAvailable(SurfaceTexture surfaceTexture);
    }

    public interface OnAttachedToWindowListener {
        void onAttachedToWindow(SurfaceTexture surfaceTexture);
    }

    private OnFrameAvailableListener mOnFrameAvailableListener;
    private Handler mFrameHandler;
    private OnAttachedToWindowListener mOnAttachedToWindowListener;
    private int mWidth = 1;
    private int mHeight = 1;
    private int mTexName;
    private long mTimestamp;
    private boolean mReleased;
    private boolean mAttached = true;
    private Bitmap mBitmap;
    private Canvas mCanvas;

    public SurfaceTexture(int texName) { this(texName, false); }
    public SurfaceTexture(int texName, boolean singleBufferMode) {
        mTexName = texName;
        ensureBitmap();
    }
    public SurfaceTexture(boolean singleBufferMode) { this(0, singleBufferMode); }

    public void setOnFrameAvailableListener(OnFrameAvailableListener listener) {
        setOnFrameAvailableListener(listener, null);
    }

    public void setOnFrameAvailableListener(OnFrameAvailableListener listener, Handler handler) {
        mOnFrameAvailableListener = listener;
        mFrameHandler = handler;
    }

    public void setDefaultBufferSize(int width, int height) {
        int w = Math.max(1, width);
        int h = Math.max(1, height);
        if (w == mWidth && h == mHeight && mBitmap != null) return;
        mWidth = w;
        mHeight = h;
        ensureBitmap();
    }

    public int getBufferWidth() { return mWidth; }
    public int getBufferHeight() { return mHeight; }

    public void updateTexImage() {
        if (mReleased) return;
        mTimestamp = System.nanoTime();
        notifyFrameAvailable();
    }

    public void releaseTexImage() { }
    public void detachFromGLContext() { mAttached = false; }
    public void attachToGLContext(int texName) {
        mTexName = texName;
        mAttached = true;
        if (mOnAttachedToWindowListener != null) {
            mOnAttachedToWindowListener.onAttachedToWindow(this);
        }
    }

    public void getTransformMatrix(float[] mtx) {
        if (mtx == null || mtx.length < 16) return;
        java.util.Arrays.fill(mtx, 0f);
        mtx[0] = mtx[5] = mtx[10] = mtx[15] = 1f;
    }

    public long getTimestamp() { return mTimestamp; }
    public void release() {
        mReleased = true;
        mBitmap = null;
        mCanvas = null;
    }
    public boolean isReleased() { return mReleased; }
    public void setOnAttachedToWindowListener(OnAttachedToWindowListener listener) {
        mOnAttachedToWindowListener = listener;
    }
    public boolean isAttached() { return mAttached; }

    public Bitmap getBitmap() { ensureBitmap(); return mBitmap; }
    public Canvas getCanvas() { ensureBitmap(); return mCanvas; }

    public void notifyFrameAvailable() {
        final OnFrameAvailableListener listener = mOnFrameAvailableListener;
        if (listener == null) return;
        if (mFrameHandler == null) listener.onFrameAvailable(this);
        else mFrameHandler.post(new Runnable() {
            @Override public void run() { listener.onFrameAvailable(SurfaceTexture.this); }
        });
    }

    private void ensureBitmap() {
        if (mReleased) return;
        if (mBitmap == null || mBitmap.getWidth() != mWidth || mBitmap.getHeight() != mHeight) {
            mBitmap = Bitmap.createBitmap(mWidth, mHeight, Bitmap.Config.ARGB_8888);
            mCanvas = new Canvas(mBitmap);
        }
    }
}
