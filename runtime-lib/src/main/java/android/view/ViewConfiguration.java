package android.view;

import android.content.Context;
import android.content.res.Resources;
import android.util.DisplayMetrics;

/**
 * Guest 侧 android.view.ViewConfiguration（lib 字节码实现）。
 *
 * <p>类供给走 boot dex：反射借用壳没有方法体（反射 API 拿不到 code_item），
 * 宿主实现又在 guest 的 JNI 过渡帧上不可调用（CheckJNI 会报
 * "invalid JNI transition frame reference"），所以这类"只读 Context / 纯常量"
 * 的工具类由 lib 提供真实方法体。
 *
 * <p>取值仍然来自 Context：密度经 Resources/DisplayMetrics（VM 侧 VmContext
 * 语义面）取得，不在 C++ 里另造一个 Context。
 */
public class ViewConfiguration {

    private static volatile ViewConfiguration sInstance;

    private final float density;

    public static ViewConfiguration get(Context context) {
        ViewConfiguration instance = sInstance;
        if (instance == null) {
            instance = new ViewConfiguration(context);
            sInstance = instance;
        }
        return instance;
    }

    private ViewConfiguration(Context context) {
        float value = 3.0f;
        if (context != null) {
            Resources resources = context.getResources();
            if (resources != null) {
                DisplayMetrics metrics = resources.getDisplayMetrics();
                if (metrics != null && metrics.density > 0f) {
                    value = metrics.density;
                }
            }
        }
        density = value;
    }

    private int scaled(float base) {
        return (int) (base * density + 0.5f);
    }

    public int getScaledTouchSlop() {
        return scaled(8.0f);
    }

    public int getScaledPagingTouchSlop() {
        return scaled(16.0f);
    }

    public int getScaledDoubleTapSlop() {
        return scaled(100.0f);
    }

    public int getScaledMinimumFlingVelocity() {
        return scaled(50.0f);
    }

    public int getScaledMaximumFlingVelocity() {
        return scaled(8000.0f);
    }

    public float getScaledHorizontalScrollFactor() {
        return 64.0f * density;
    }

    public float getScaledVerticalScrollFactor() {
        return 64.0f * density;
    }

    public int getScaledScrollBarSize() {
        return scaled(8.0f);
    }

    public static int getScrollBarSize() {
        return 8;
    }

    public static int getScrollbarFadeDuration() {
        return 250;
    }

    public static int getScrollDefaultDelay() {
        return 300;
    }

    public int getScaledOverflingDistance() {
        return scaled(12.0f);
    }

    public int getScaledOverscrollDistance() {
        return scaled(32.0f);
    }

    public boolean hasPermanentMenuKey() {
        return false;
    }

    public static float getScrollFriction() {
        return 0.015f;
    }

    public static int getTapTimeout() {
        return 100;
    }

    public static int getLongPressTimeout() {
        return 500;
    }

    public static int getDoubleTapTimeout() {
        return 300;
    }

    public static int getDoubleTapMinTime() {
        return 40;
    }

    public static int getPressedStateDuration() {
        return 64;
    }

    public static int getJumpTapTimeout() {
        return 500;
    }

    public static int getKeyRepeatTimeout() {
        return 500;
    }

    public static int getKeyRepeatDelay() {
        return 50;
    }
}
