package android.app;

/**
 * Guest 侧 android.app.TimePickerDialog（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class TimePickerDialog extends android.app.AlertDialog implements android.content.DialogInterface.OnClickListener {

    public TimePickerDialog() {
        super((android.content.Context) null);
    }

    public TimePickerDialog(android.content.Context a0, android.app.TimePickerDialog.OnTimeSetListener a1, int a2, int a3, boolean a4) {
        super(a0);
    }

    public TimePickerDialog(android.content.Context a0, int a1, android.app.TimePickerDialog.OnTimeSetListener a2, int a3, int a4, boolean a5) {
        super(a0);
    }

    public void onTimeChanged(android.widget.TimePicker a0, int a1, int a2) {
    }

    public void show() {
    }

    public void onClick(android.content.DialogInterface a0, int a1) {
    }

    public void updateTime(int a0, int a1) {
    }

    public android.os.Bundle onSaveInstanceState() {
        return null;
    }

    public void onRestoreInstanceState(android.os.Bundle a0) {
    }

    public interface OnTimeSetListener {

        default void onTimeSet(android.widget.TimePicker a0, int a1, int a2) {
        }
    }
}
