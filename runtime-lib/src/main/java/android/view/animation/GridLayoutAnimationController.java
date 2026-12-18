package android.view.animation;

/**
 * Guest 侧 android.view.animation.GridLayoutAnimationController（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class GridLayoutAnimationController extends android.view.animation.LayoutAnimationController {

    public static final int DIRECTION_BOTTOM_TO_TOP = 2;
    public static final int DIRECTION_HORIZONTAL_MASK = 1;
    public static final int DIRECTION_LEFT_TO_RIGHT = 0;
    public static final int DIRECTION_RIGHT_TO_LEFT = 1;
    public static final int DIRECTION_TOP_TO_BOTTOM = 0;
    public static final int DIRECTION_VERTICAL_MASK = 2;
    public static final int PRIORITY_COLUMN = 1;
    public static final int PRIORITY_NONE = 0;
    public static final int PRIORITY_ROW = 2;

    public GridLayoutAnimationController(android.content.Context a0, android.util.AttributeSet a1) {
        super((Animation) null);
    }

    public GridLayoutAnimationController(android.view.animation.Animation a0) {
        super(a0);
    }

    public GridLayoutAnimationController(android.view.animation.Animation a0, float a1, float a2) {
        super(a0);
    }

    public float getColumnDelay() {
        return 0.0f;
    }

    public void setColumnDelay(float a0) {
    }

    public float getRowDelay() {
        return 0.0f;
    }

    public void setRowDelay(float a0) {
    }

    public int getDirection() {
        return 0;
    }

    public void setDirection(int a0) {
    }

    public int getDirectionPriority() {
        return 0;
    }

    public void setDirectionPriority(int a0) {
    }

    public boolean willOverlap() {
        return false;
    }

    public long getDelayForView(android.view.View a0) {
        return 0L;
    }

    public class AnimationParameters extends android.view.animation.LayoutAnimationController.AnimationParameters {

        public int column = 0;
        public int columnsCount = 0;
        public int row = 0;
        public int rowsCount = 0;

        public AnimationParameters() {
        }
    }
}
