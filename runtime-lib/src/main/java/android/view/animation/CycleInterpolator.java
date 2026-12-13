package android.view.animation;

/**
 * Guest 侧 android.view.animation.CycleInterpolator（lib owner）。
 *
 * <p>周期插值（正弦）。
 */
public class CycleInterpolator implements Interpolator {

    private final float mCycles;

    public CycleInterpolator(float cycles) {
        mCycles = cycles;
    }

    @Override
    public float getInterpolation(float input) {
        return (float) Math.sin(2 * mCycles * Math.PI * input);
    }
}
