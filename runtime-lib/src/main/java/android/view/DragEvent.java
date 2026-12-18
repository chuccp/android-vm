package android.view;

/**
 * Guest 侧 android.view.DragEvent（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DragEvent implements android.os.Parcelable {

    public static final int ACTION_DRAG_ENDED = 4;
    public static final int ACTION_DRAG_ENTERED = 5;
    public static final int ACTION_DRAG_EXITED = 6;
    public static final int ACTION_DRAG_LOCATION = 2;
    public static final int ACTION_DRAG_STARTED = 1;
    public static final int ACTION_DROP = 3;
    public static final android.os.Parcelable.Creator CREATOR = null;

    public DragEvent() {
    }

    public int getAction() {
        return 0;
    }

    public float getX() {
        return 0.0f;
    }

    public float getY() {
        return 0.0f;
    }

    public android.content.ClipData getClipData() {
        return null;
    }

    public android.content.ClipDescription getClipDescription() {
        return null;
    }

    public java.lang.Object getLocalState() {
        return null;
    }

    public boolean getResult() {
        return false;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
