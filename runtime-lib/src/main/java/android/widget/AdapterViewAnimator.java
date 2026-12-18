package android.widget;

/**
 * Guest 侧 android.widget.AdapterViewAnimator（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AdapterViewAnimator extends android.widget.AdapterView<android.widget.Adapter> implements android.widget.Advanceable {

    public AdapterViewAnimator(android.content.Context a0) {
        super(a0);
    }

    public AdapterViewAnimator(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0);
    }

    public AdapterViewAnimator(android.content.Context a0, android.util.AttributeSet a1, int a2) {
        super(a0);
    }

    public AdapterViewAnimator(android.content.Context a0, android.util.AttributeSet a1, int a2, int a3) {
        super(a0);
    }

    public void setDisplayedChild(int a0) {
    }

    public int getDisplayedChild() {
        return 0;
    }

    public void showNext() {
    }

    public void showPrevious() {
    }

    public boolean onTouchEvent(android.view.MotionEvent a0) {
        return false;
    }

    public void onMeasure(int a0, int a1) {
    }

    public void onLayout(boolean a0, int a1, int a2, int a3, int a4) {
    }

    public android.os.Parcelable onSaveInstanceState() {
        return null;
    }

    public void onRestoreInstanceState(android.os.Parcelable a0) {
    }

    public android.view.View getCurrentView() {
        return null;
    }

    public android.animation.ObjectAnimator getInAnimation() {
        return null;
    }

    public void setInAnimation(android.animation.ObjectAnimator a0) {
    }

    public android.animation.ObjectAnimator getOutAnimation() {
        return null;
    }

    public void setOutAnimation(android.animation.ObjectAnimator a0) {
    }

    public void setInAnimation(android.content.Context a0, int a1) {
    }

    public void setOutAnimation(android.content.Context a0, int a1) {
    }

    public void setAnimateFirstView(boolean a0) {
    }

    public int getBaseline() {
        return 0;
    }

    public android.widget.Adapter getAdapter() {
        return null;
    }

    public void setAdapter(android.widget.Adapter a0) {
    }

    public void setRemoteViewsAdapter(android.content.Intent a0) {
    }

    public void setSelection(int a0) {
    }

    public android.view.View getSelectedView() {
        return null;
    }

    public void deferNotifyDataSetChanged() {
    }

    public boolean onRemoteAdapterConnected() {
        return false;
    }

    public void onRemoteAdapterDisconnected() {
    }

    public void advance() {
    }

    public void fyiWillBeAdvancedByHostKThx() {
    }

    public java.lang.CharSequence getAccessibilityClassName() {
        return null;
    }
}
