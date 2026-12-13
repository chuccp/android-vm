package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.SeekBar（lib owner）。
 *
 * <p>状态面 + OnSeekBarChangeListener。
 */
public class SeekBar extends ProgressBar {

    public SeekBar(Context context) {
        super(context);
    }

    public SeekBar(Context context, android.util.AttributeSet attrs) {
        super(context, attrs);
    }

    public SeekBar(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public SeekBar(Context context, android.util.AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public interface OnSeekBarChangeListener {
        void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser);

        void onStartTrackingTouch(SeekBar seekBar);

        void onStopTrackingTouch(SeekBar seekBar);
    }

    private OnSeekBarChangeListener mOnSeekBarChangeListener;

    public void setOnSeekBarChangeListener(OnSeekBarChangeListener listener) {
        mOnSeekBarChangeListener = listener;
    }

    public void setThumb(android.graphics.drawable.Drawable thumb) {
    }

    public void setProgressTintList(Object tint) {
    }
}
