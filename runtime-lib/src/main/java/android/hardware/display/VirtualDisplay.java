package android.hardware.display;

/**
 * Guest 侧 android.hardware.display.VirtualDisplay（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class VirtualDisplay {

    public VirtualDisplay() {
    }

    public android.view.Display getDisplay() {
        return null;
    }

    public android.view.Surface getSurface() {
        return null;
    }

    public void setSurface(android.view.Surface a0) {
    }

    public void resize(int a0, int a1, int a2) {
    }

    public void release() {
    }

    public java.lang.String toString() {
        return null;
    }

    public class Callback {

        public Callback() {
        }

        public void onPaused() {
        }

        public void onResumed() {
        }

        public void onStopped() {
        }
    }
}
