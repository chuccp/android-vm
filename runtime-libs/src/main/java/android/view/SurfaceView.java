package android.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;
import android.util.AttributeSet;

import java.util.ArrayList;

/** SurfaceView backed by an actual SurfaceTexture and publish-on-unlock Surface. */
public class SurfaceView extends View {
    public static final int SURFACE_TYPE_NORMAL = 0;
    public static final int SURFACE_TYPE_HARDWARE = 1;
    public static final int SURFACE_TYPE_GPU = 2;

    private final SurfaceTexture mSurfaceTexture = new SurfaceTexture(0);
    private final Surface mSurface = new Surface(mSurfaceTexture);
    private final Holder mHolder = new Holder();
    private final ArrayList<SurfaceHolder.Callback> mCallbacks = new ArrayList<>();
    private boolean mSurfaceCreated;
    private boolean mAttached;
    private boolean mKeepScreenOn;
    private int mFormat = PixelFormat.RGBA_8888;
    private boolean mSecure;
    private boolean mZOrderOnTop;
    private boolean mZOrderMediaOverlay;
    private int mSurfaceType = SURFACE_TYPE_NORMAL;

    public SurfaceView(Context context) { this(context, null); }
    public SurfaceView(Context context, AttributeSet attrs) { this(context, attrs, 0); }
    public SurfaceView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        mSurfaceTexture.setOnFrameAvailableListener(new SurfaceTexture.OnFrameAvailableListener() {
            @Override public void onFrameAvailable(SurfaceTexture surfaceTexture) {
                invalidate();
            }
        });
    }
    public SurfaceView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        this(context, attrs, defStyleAttr);
    }

    public SurfaceHolder getHolder() { return mHolder; }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        mAttached = true;
        createSurfaceIfNeeded(getWidth(), getHeight());
    }

    @Override protected void onDetachedFromWindow() {
        destroySurface();
        mAttached = false;
        super.onDetachedFromWindow();
    }

    @Override protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        if (w <= 0 || h <= 0) return;
        mSurfaceTexture.setDefaultBufferSize(w, h);
        if (!mSurfaceCreated) createSurfaceIfNeeded(w, h);
        else notifyChanged(mFormat, w, h);
    }

    private void createSurfaceIfNeeded(int width, int height) {
        if (mSurfaceCreated || !mAttached || width <= 0 || height <= 0) return;
        mSurfaceTexture.setDefaultBufferSize(width, height);
        mSurfaceCreated = true;
        for (SurfaceHolder.Callback callback :
                new ArrayList<>(mCallbacks)) callback.surfaceCreated(mHolder);
        notifyChanged(mFormat, width, height);
    }

    private void notifyChanged(int format, int width, int height) {
        for (SurfaceHolder.Callback callback :
                new ArrayList<>(mCallbacks)) callback.surfaceChanged(mHolder, format, width, height);
    }

    private void destroySurface() {
        if (!mSurfaceCreated) return;
        mSurfaceCreated = false;
        for (SurfaceHolder.Callback callback :
                new ArrayList<>(mCallbacks)) callback.surfaceDestroyed(mHolder);
    }

    public void setZOrderOnTop(boolean onTop) {
        mZOrderOnTop = onTop;
        setElevation(onTop ? 1f : 0f);
    }
    public void setZOrderMediaOverlay(boolean overlay) {
        mZOrderMediaOverlay = overlay;
        setElevation(overlay ? 0.5f : 0f);
    }
    public boolean isZOrderOnTop() { return mZOrderOnTop; }
    public boolean isZOrderMediaOverlay() { return mZOrderMediaOverlay; }
    public void setSecure(boolean secure) { mSecure = secure; }
    public boolean isSecure() { return mSecure; }
    public void setVisibility(int visibility) {
        super.setVisibility(visibility);
        if (visibility == VISIBLE) createSurfaceIfNeeded(getWidth(), getHeight());
    }

    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        android.graphics.Bitmap bitmap = mSurface.getBitmap();
        if (bitmap != null) {
            canvas.drawBitmap(bitmap, 0f, 0f, null);
        }
    }

    private final class Holder implements SurfaceHolder, SurfaceHolder.Callback2 {
        private int mFixedWidth;
        private int mFixedHeight;

        @Override public void addCallback(SurfaceHolder.Callback callback) {
            if (callback == null || mCallbacks.contains(callback)) return;
            mCallbacks.add(callback);
            if (mSurfaceCreated) {
                callback.surfaceCreated(this);
                callback.surfaceChanged(this, mFormat, getWidth(), getHeight());
            }
        }
        @Override public void removeCallback(SurfaceHolder.Callback callback) {
            mCallbacks.remove(callback);
        }
        @Override public boolean isCreating() { return mSurfaceCreated; }
        @Override public void setType(int type) { mSurfaceType = type; }
        @Override public void setFixedSize(int width, int height) {
            mFixedWidth = width;
            mFixedHeight = height;
            mSurfaceTexture.setDefaultBufferSize(width, height);
            createSurfaceIfNeeded(width, height);
        }
        @Override public void setSizeFromLayout() {
            mFixedWidth = 0;
            mFixedHeight = 0;
            mSurfaceTexture.setDefaultBufferSize(Math.max(1, getWidth()),
                    Math.max(1, getHeight()));
            if (mSurfaceCreated) notifyChanged(mFormat,
                    Math.max(1, getWidth()), Math.max(1, getHeight()));
        }
        @Override public void setFormat(int format) { mFormat = format; }
        @Override public void setKeepScreenOn(boolean screenOn) {
            mKeepScreenOn = screenOn;
            SurfaceView.this.setKeepScreenOn(screenOn);
        }
        @Override public Canvas lockCanvas() { return lockCanvas(null); }
        @Override public Canvas lockCanvas(Rect dirty) { return mSurface.lockCanvas(dirty); }
        @Override public void unlockCanvasAndPost(Canvas canvas) {
            mSurface.unlockCanvasAndPost(canvas);
        }
        @Override public Rect getSurfaceFrame() {
            int w = mFixedWidth > 0 ? mFixedWidth : getWidth();
            int h = mFixedHeight > 0 ? mFixedHeight : getHeight();
            return new Rect(0, 0, w, h);
        }
        @Override public Surface getSurface() { return mSurface; }
        @Override public void surfaceCreated(SurfaceHolder holder) { }
        @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) { }
        @Override public void surfaceDestroyed(SurfaceHolder holder) { }
        @Override public void surfaceRedrawNeeded(SurfaceHolder holder) { invalidate(); }
    }
}
