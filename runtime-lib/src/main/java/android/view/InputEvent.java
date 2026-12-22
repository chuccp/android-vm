package android.view;

import android.os.Parcelable;

/**
 * Guest-side base type for Android input events.
 *
 * <p>抽象基类本身没有状态字段，无法自行提供 CREATOR；具体子类
 * {@link KeyEvent}/{@link MotionEvent} 各自实现 writeToParcel 与 CREATOR，
 * 写入 Parcel 时按运行时具体类反射取其 CREATOR。
 */
public abstract class InputEvent implements Parcelable {

    /** AOSP InputEvent.getSource 兜底（子类 MotionEvent/KeyEvent 覆盖）。 */
    public int getSource() {
        return 0;
    }

    /** AOSP InputEvent.isFromSource：源能力位包含关系。 */
    public boolean isFromSource(int source) {
        return (getSource() & source) == source;
    }
}
