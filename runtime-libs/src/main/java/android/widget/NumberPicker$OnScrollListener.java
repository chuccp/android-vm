package android.widget;

public interface NumberPicker$OnScrollListener {
    int SCROLL_STATE_TOUCH_SCROLL = 1;
    int SCROLL_STATE_FLING = 2;
    int SCROLL_STATE_IDLE = 0;
    void onScrollStateChange(NumberPicker view, int scrollState);
}
