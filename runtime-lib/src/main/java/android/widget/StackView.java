package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.StackView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class StackView extends FrameLayout {

    public StackView(Context context) {
        super(context);
    }

    public StackView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public StackView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public StackView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private Adapter mAdapter;

    /** AOSP 同形：数据适配器（描述符是 Adapter，不接受 Object 形参）。 */
    public <T extends Adapter> void setAdapter(T adapter) {
        mAdapter = adapter;
    }

    public Adapter getAdapter() {
        return mAdapter;
    }

    public void showNext() {
    }

    public void showPrevious() {
    }

    public void setDisplayedChild(int whichChild) {
    }

    public int getDisplayedChild() {
        return 0;
    }

    public void setInAnimation(android.view.animation.Animation animation) {
    }

    public void setOutAnimation(android.view.animation.Animation animation) {
    }
}
