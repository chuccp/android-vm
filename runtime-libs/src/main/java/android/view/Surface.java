package android.view;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;
import android.os.Parcel;
import android.os.Parcelable;

/** Canvas-backed Surface buffer with lock/post lifecycle. */
public class Surface implements Parcelable {
    public static class OutOfResourcesException extends RuntimeException {
        public OutOfResourcesException() { }
        public OutOfResourcesException(String message) { super(message); }
    }

    public static final int ROTATION_0 = 0;
    public static final int ROTATION_90 = 1;
    public static final int ROTATION_180 = 2;
    public static final int ROTATION_270 = 3;

    private SurfaceTexture mSurfaceTexture;
    private Bitmap mBitmap;
    private Canvas mCanvas;
    private boolean mValid;
    private boolean mLocked;
    private float mFrameRate;
    private int mFrameRateCompatibility;

    public Surface() { }

    public Surface(SurfaceTexture surfaceTexture) {
        mSurfaceTexture = surfaceTexture;
        mValid = surfaceTexture != null && !surfaceTexture.isReleased();
        if (mValid) lockBuffer();
    }

    private Surface(Parcel in) {
        mValid = in.readInt() != 0;
        mFrameRate = in.readFloat();
        mFrameRateCompatibility = in.readInt();
        if (mValid) {
            mSurfaceTexture = new SurfaceTexture(0);
            lockBuffer();
        }
    }

    public boolean isValid() { return mValid; }

    public void release() {
        mValid = false;
        mLocked = false;
        mCanvas = null;
        mBitmap = null;
    }

    public Canvas lockCanvas(Rect dirty) {
        if (!mValid) return null;
        lockBuffer();
        mLocked = true;
        return mCanvas;
    }

    public Canvas lockHardwareCanvas() { return lockCanvas(null); }

    public void unlockCanvasAndPost(Canvas canvas) {
        if (!mValid || !mLocked) return;
        mLocked = false;
        if (mSurfaceTexture != null) mSurfaceTexture.notifyFrameAvailable();
    }

    public void setFrameRate(float frameRate, int compatibility) {
        mFrameRate = frameRate;
        mFrameRateCompatibility = compatibility;
    }
    float getFrameRateForVm() { return mFrameRate; }
    int getFrameRateCompatibilityForVm() { return mFrameRateCompatibility; }
    public SurfaceTexture getSurfaceTexture() { return mSurfaceTexture; }
    public Bitmap getBitmap() {
        if (!mValid) return null;
        lockBuffer();
        return mBitmap;
    }

    private void lockBuffer() {
        if (mSurfaceTexture != null) {
            mBitmap = mSurfaceTexture.getBitmap();
            mCanvas = mSurfaceTexture.getCanvas();
        } else if (mBitmap == null) {
            mBitmap = Bitmap.createBitmap(1, 1, Bitmap.Config.ARGB_8888);
            mCanvas = new Canvas(mBitmap);
        }
    }

    @Override public String toString() {
        return mValid ? "Surface(valid)" : "Surface(invalid)";
    }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(mValid ? 1 : 0);
        dest.writeFloat(mFrameRate);
        dest.writeInt(mFrameRateCompatibility);
    }

    public static final Parcelable.Creator<Surface> CREATOR =
            new Parcelable.Creator<Surface>() {
                @Override public Surface createFromParcel(Parcel in) {
                    return new Surface(in);
                }
                @Override public Surface[] newArray(int size) { return new Surface[size]; }
            };
}
