package android.view.animation;

/**
 * Guest 侧 android.view.animation.DecelerateInterpolator（lib owner）。
 *
 * <p>减速插值：先快后慢；缺它会让 ViewPager2/RecyclerView 的 inflate 链以 NoClassDefFoundError 失败。
 */
public class DecelerateInterpolator implements Interpolator {

    private final float mFactor;

    public DecelerateInterpolator() {
        mFactor = 1.0f;
    }

    public DecelerateInterpolator(float factor) {
        mFactor = factor;
    }

    @Override
    public float getInterpolation(float input) {
        if (mFactor == 1.0f) {
            return 1.0f - (1.0f - input) * (1.0f - input);
        }
        return (float) (1.0f - Math.pow(1.0f - input, 2.0f * mFactor));
    }
}
