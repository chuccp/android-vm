package android.view;

/**
 * Guest 侧 android.view.OrientationEventListener（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class OrientationEventListener {

    public static final int ORIENTATION_UNKNOWN = -1;

    public OrientationEventListener() {
    }

    public OrientationEventListener(android.content.Context a0) {
    }

    public OrientationEventListener(android.content.Context a0, int a1) {
    }

    public void enable() {
    }

    public void disable() {
    }

    public boolean canDetectOrientation() {
        return false;
    }

    public void onOrientationChanged(int a0) {
    }
}
