package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
/**
 * Guest 侧 android.widget.Space（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link View} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class Space extends View {

    public Space(Context context) {
        super(context);
    }

    public Space(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public Space(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public Space(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }
}
