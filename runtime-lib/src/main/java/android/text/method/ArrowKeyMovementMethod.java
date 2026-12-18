package android.text.method;

/**
 * AOSP android.text.method.ArrowKeyMovementMethod：方向键移动光标的移动方法。
 *
 * <p>VM 无选区/光标状态机，默认实现不消费按键（不伪造光标移动）。
 */
public class ArrowKeyMovementMethod extends BaseMovementMethod {

    private static ArrowKeyMovementMethod sInstance;

    public static MovementMethod getInstance() {
        if (sInstance == null) sInstance = new ArrowKeyMovementMethod();
        return sInstance;
    }

    @Override
    public boolean canSelectArbitrarily() {
        return true;
    }
}
