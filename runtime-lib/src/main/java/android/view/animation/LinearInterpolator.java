package android.view.animation;

/**
 * Guest 侧 android.view.animation.LinearInterpolator（lib owner）。
 *
 * <p>线性插值：输出等于输入（androidx 滚动/动画常驻使用）。
 */
public class LinearInterpolator implements Interpolator {

    public LinearInterpolator() {
    }

    @Override
    public float getInterpolation(float input) {
        return input;
    }
}
