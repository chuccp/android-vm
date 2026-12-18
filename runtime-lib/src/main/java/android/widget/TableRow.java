package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.TableRow（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link LinearLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class TableRow extends LinearLayout {

    public TableRow(Context context) {
        super(context);
    }

    public TableRow(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public TableRow(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public TableRow(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public class LayoutParams extends android.widget.LinearLayout.LayoutParams {

        public int column = 0;
        public int span = 0;

        LayoutParams(android.content.Context a0, android.util.AttributeSet a1) {
            super((android.view.ViewGroup.LayoutParams) null);
        }

        LayoutParams(int a0, int a1) {
            super((android.view.ViewGroup.LayoutParams) null);
        }

        LayoutParams(int a0, int a1, float a2) {
            super((android.view.ViewGroup.LayoutParams) null);
        }

        LayoutParams() {
            super((android.view.ViewGroup.LayoutParams) null);
        }

        LayoutParams(int a0) {
            super((android.view.ViewGroup.LayoutParams) null);
        }

        LayoutParams(android.view.ViewGroup.LayoutParams a0) {
            super(a0);
        }

        LayoutParams(android.view.ViewGroup.MarginLayoutParams a0) {
            super((android.view.ViewGroup.LayoutParams) null);
        }

        public void setBaseAttributes(android.content.res.TypedArray a0, int a1, int a2) {
        }
    }
}
