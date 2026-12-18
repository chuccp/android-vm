package android.widget;

/**
 * Guest 侧 android.widget.ListPopupWindow（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ListPopupWindow {

    public static final int INPUT_METHOD_FROM_FOCUSABLE = 0;
    public static final int INPUT_METHOD_NEEDED = 1;
    public static final int INPUT_METHOD_NOT_NEEDED = 2;
    public static final int MATCH_PARENT = -1;
    public static final int POSITION_PROMPT_ABOVE = 0;
    public static final int POSITION_PROMPT_BELOW = 1;
    public static final int WRAP_CONTENT = -2;

    public ListPopupWindow() {
    }

    public ListPopupWindow(android.content.Context a0) {
    }

    public ListPopupWindow(android.content.Context a0, android.util.AttributeSet a1) {
    }

    public ListPopupWindow(android.content.Context a0, android.util.AttributeSet a1, int a2) {
    }

    public ListPopupWindow(android.content.Context a0, android.util.AttributeSet a1, int a2, int a3) {
    }

    public void setAdapter(android.widget.ListAdapter a0) {
    }

    public void setPromptPosition(int a0) {
    }

    public int getPromptPosition() {
        return 0;
    }

    public void setModal(boolean a0) {
    }

    public boolean isModal() {
        return false;
    }

    public void setSoftInputMode(int a0) {
    }

    public int getSoftInputMode() {
        return 0;
    }

    public void setListSelector(android.graphics.drawable.Drawable a0) {
    }

    public android.graphics.drawable.Drawable getBackground() {
        return null;
    }

    public void setBackgroundDrawable(android.graphics.drawable.Drawable a0) {
    }

    public void setAnimationStyle(int a0) {
    }

    public int getAnimationStyle() {
        return 0;
    }

    public android.view.View getAnchorView() {
        return null;
    }

    public void setAnchorView(android.view.View a0) {
    }

    public int getHorizontalOffset() {
        return 0;
    }

    public void setHorizontalOffset(int a0) {
    }

    public int getVerticalOffset() {
        return 0;
    }

    public void setVerticalOffset(int a0) {
    }

    public void setEpicenterBounds(android.graphics.Rect a0) {
    }

    public android.graphics.Rect getEpicenterBounds() {
        return null;
    }

    public void setDropDownGravity(int a0) {
    }

    public int getWidth() {
        return 0;
    }

    public void setWidth(int a0) {
    }

    public void setContentWidth(int a0) {
    }

    public int getHeight() {
        return 0;
    }

    public void setHeight(int a0) {
    }

    public void setWindowLayoutType(int a0) {
    }

    public void setOnItemClickListener(android.widget.AdapterView.OnItemClickListener a0) {
    }

    public void setOnItemSelectedListener(android.widget.AdapterView.OnItemSelectedListener a0) {
    }

    public void setPromptView(android.view.View a0) {
    }

    public void postShow() {
    }

    public void show() {
    }

    public void dismiss() {
    }

    public void setOnDismissListener(android.widget.PopupWindow.OnDismissListener a0) {
    }

    public void setInputMethodMode(int a0) {
    }

    public int getInputMethodMode() {
        return 0;
    }

    public void setSelection(int a0) {
    }

    public void clearListSelection() {
    }

    public boolean isShowing() {
        return false;
    }

    public boolean isInputMethodNotNeeded() {
        return false;
    }

    public boolean performItemClick(int a0) {
        return false;
    }

    public java.lang.Object getSelectedItem() {
        return null;
    }

    public int getSelectedItemPosition() {
        return 0;
    }

    public long getSelectedItemId() {
        return 0L;
    }

    public android.view.View getSelectedView() {
        return null;
    }

    public android.widget.ListView getListView() {
        return null;
    }

    public boolean onKeyDown(int a0, android.view.KeyEvent a1) {
        return false;
    }

    public boolean onKeyUp(int a0, android.view.KeyEvent a1) {
        return false;
    }

    public boolean onKeyPreIme(int a0, android.view.KeyEvent a1) {
        return false;
    }

    public android.view.View.OnTouchListener createDragToOpenListener(android.view.View a0) {
        return null;
    }
}
