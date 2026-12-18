package android.app;

/**
 * Guest 侧 android.app.DatePickerDialog（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DatePickerDialog extends android.app.AlertDialog implements android.content.DialogInterface.OnClickListener {

    public DatePickerDialog() {
        super((android.content.Context) null);
    }

    public DatePickerDialog(android.content.Context a0) {
        super(a0);
    }

    public DatePickerDialog(android.content.Context a0, int a1) {
        super(a0);
    }

    public DatePickerDialog(android.content.Context a0, android.app.DatePickerDialog.OnDateSetListener a1, int a2, int a3, int a4) {
        super(a0);
    }

    public DatePickerDialog(android.content.Context a0, int a1, android.app.DatePickerDialog.OnDateSetListener a2, int a3, int a4, int a5) {
        super(a0);
    }

    public void onDateChanged(android.widget.DatePicker a0, int a1, int a2, int a3) {
    }

    public void setOnDateSetListener(android.app.DatePickerDialog.OnDateSetListener a0) {
    }

    public void onClick(android.content.DialogInterface a0, int a1) {
    }

    public android.widget.DatePicker getDatePicker() {
        return null;
    }

    public void updateDate(int a0, int a1, int a2) {
    }

    public android.os.Bundle onSaveInstanceState() {
        return null;
    }

    public void onRestoreInstanceState(android.os.Bundle a0) {
    }

    public interface OnDateSetListener {

        default void onDateSet(android.widget.DatePicker a0, int a1, int a2, int a3) {
        }
    }
}
