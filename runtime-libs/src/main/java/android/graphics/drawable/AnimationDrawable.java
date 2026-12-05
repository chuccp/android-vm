package android.graphics.drawable;

import android.graphics.Canvas;
import android.os.Handler;
import android.os.Looper;

import java.util.ArrayList;

/**
 * Frame-list drawable backed by the guest main Looper.
 */
public class AnimationDrawable extends Drawable {
    private final ArrayList<Drawable> mFrames = new ArrayList<Drawable>();
    private final ArrayList<Integer> mDurations = new ArrayList<Integer>();
    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private final Runnable mNextFrame = new Runnable() {
        @Override
        public void run() {
            nextFrame();
        }
    };
    private int mCurrentFrame;
    private boolean mRunning;
    private boolean mOneShot;

    public AnimationDrawable() {
    }

    public void addFrame(Drawable frame, int duration) {
        if (frame != null && duration >= 0) {
            mFrames.add(frame);
            mDurations.add(duration);
        }
    }

    @Override
    public void draw(Canvas canvas) {
        if (mCurrentFrame >= 0 && mCurrentFrame < mFrames.size()) {
            Drawable frame = mFrames.get(mCurrentFrame);
            frame.setBounds(getBounds());
            frame.draw(canvas);
        }
    }

    public void start() {
        if (mRunning || mFrames.isEmpty()) return;
        mRunning = true;
        mCurrentFrame = 0;
        scheduleNext();
    }

    public void stop() {
        mRunning = false;
        mHandler.removeCallbacks(mNextFrame);
    }

    public boolean isRunning() {
        return mRunning;
    }

    public void setOneShot(boolean oneShot) {
        mOneShot = oneShot;
    }

    public boolean isOneShot() {
        return mOneShot;
    }

    public boolean selectDrawable(int index) {
        if (index < 0 || index >= mFrames.size()) return false;
        mCurrentFrame = index;
        invalidateSelf();
        return true;
    }

    public Drawable getFrame(int index) {
        return index >= 0 && index < mFrames.size() ? mFrames.get(index) : null;
    }

    public int getNumberOfFrames() {
        return mFrames.size();
    }

    public int getDuration(int index) {
        return index >= 0 && index < mDurations.size() ? mDurations.get(index) : 0;
    }

    public void setAlpha(int alpha) {
        super.setAlpha(alpha);
        for (int i = 0; i < mFrames.size(); i++) mFrames.get(i).setAlpha(alpha);
    }

    @Override
    public ConstantState getConstantState() {
        return null;
    }

    private void scheduleNext() {
        if (!mRunning || mFrames.isEmpty()) return;
        mHandler.postDelayed(mNextFrame,
                Math.max(1, mDurations.get(mCurrentFrame)));
        invalidateSelf();
    }

    private void nextFrame() {
        if (!mRunning || mFrames.isEmpty()) return;
        if (mCurrentFrame + 1 >= mFrames.size()) {
            if (mOneShot) {
                stop();
                return;
            }
            mCurrentFrame = 0;
        } else {
            mCurrentFrame++;
        }
        scheduleNext();
    }
}
