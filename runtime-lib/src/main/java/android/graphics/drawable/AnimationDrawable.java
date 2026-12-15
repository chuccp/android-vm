package android.graphics.drawable;

import android.graphics.Canvas;
import android.os.SystemClock;
import android.view.Choreographer;

import java.util.ArrayList;

/** Guest frame-by-frame drawable animation. */
public class AnimationDrawable extends Drawable {
    private static final class Frame {
        final Drawable drawable;
        final int duration;

        Frame(Drawable drawable, int duration) {
            this.drawable = drawable;
            this.duration = Math.max(0, duration);
        }
    }

    private final ArrayList<Frame> mFrames = new ArrayList<Frame>();
    private int mCurrentFrame = -1;
    private boolean mOneShot;
    private boolean mRunning;
    private long mFrameStart;
    private Choreographer mChoreographer;
    private final Choreographer.FrameCallback mCallback =
            new Choreographer.FrameCallback() {
                @Override
                public void doFrame(long frameTimeNanos) {
                    nextFrame();
                }
            };

    public AnimationDrawable() {
    }

    public void addFrame(Drawable frame, int duration) {
        if (frame != null) mFrames.add(new Frame(frame, duration));
    }

    public void setOneShot(boolean oneShot) {
        mOneShot = oneShot;
    }

    public boolean isOneShot() {
        return mOneShot;
    }

    public int getNumberOfFrames() {
        return mFrames.size();
    }

    public Drawable getFrame(int index) {
        return index >= 0 && index < mFrames.size() ? mFrames.get(index).drawable : null;
    }

    public int getDuration(int index) {
        return index >= 0 && index < mFrames.size() ? mFrames.get(index).duration : 0;
    }

    public int getDuration() {
        int total = 0;
        for (int i = 0; i < mFrames.size(); i++) total += mFrames.get(i).duration;
        return total;
    }

    public void start() {
        if (mFrames.isEmpty()) return;
        mRunning = true;
        mCurrentFrame = 0;
        mFrameStart = SystemClock.uptimeMillis();
        if (mChoreographer == null) mChoreographer = Choreographer.getMainInstance();
        mChoreographer.postFrameCallback(mCallback);
        invalidateSelf();
    }

    public void stop() {
        mRunning = false;
        if (mChoreographer != null) {
            mChoreographer.removeFrameCallback(mCallback);
        }
    }

    public boolean isRunning() {
        return mRunning;
    }

    private void nextFrame() {
        if (!mRunning || mFrames.isEmpty()) return;
        long now = SystemClock.uptimeMillis();
        Frame current = mFrames.get(Math.max(0, mCurrentFrame));
        long elapsed = now - mFrameStart;
        if (elapsed >= Math.max(1, current.duration)) {
            mCurrentFrame++;
            if (mCurrentFrame >= mFrames.size()) {
                if (mOneShot) {
                    mCurrentFrame = mFrames.size() - 1;
                    stop();
                    invalidateSelf();
                    return;
                }
                mCurrentFrame = 0;
            }
            mFrameStart = now;
            invalidateSelf();
        }
        if (mRunning) mChoreographer.postFrameCallback(mCallback);
    }

    @Override
    public void draw(Canvas canvas) {
        if (mCurrentFrame < 0 || mCurrentFrame >= mFrames.size()) return;
        Drawable frame = mFrames.get(mCurrentFrame).drawable;
        if (frame != null) {
            frame.setBounds(getBounds());
            frame.draw(canvas);
        }
    }

    @Override
    public void setAlpha(int alpha) {
    }

    @Override
    public void setColorFilter(android.graphics.ColorFilter colorFilter) {
    }

    @Override
    public int getOpacity() {
        return 255;
    }

    @Override
    public ConstantState getConstantState() {
        return null;
    }
}
