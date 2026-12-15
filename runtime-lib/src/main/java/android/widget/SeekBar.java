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

    /** Material SeekBar 的 wrap_content 高度来自轨道/滑块，不是 48dp 控件行。 */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        float density = 1f;
        if (getContext() != null && getContext().getResources() != null) {
            density = getContext().getResources().getDisplayMetrics().density;
        }
        if (density <= 0f) density = 1f;
        int desiredWidth = Math.round(200f * density)
                + getPaddingLeft() + getPaddingRight();
        int desiredHeight = Math.round(18f * density)
                + getPaddingTop() + getPaddingBottom();
        setMeasuredDimension(resolveSize(desiredWidth, widthMeasureSpec),
                resolveSize(desiredHeight, heightMeasureSpec));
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

    /** 宿主 SeekBar 语义回灌入口。 */
    public void onHostStartTrackingTouch() {
        if (mOnSeekBarChangeListener != null) {
            mOnSeekBarChangeListener.onStartTrackingTouch(this);
        }
    }

    /** 宿主 SeekBar 语义回灌入口。 */
    public void onHostProgressChanged(int progress) {
        setProgress(progress);
        if (mOnSeekBarChangeListener != null) {
            mOnSeekBarChangeListener.onProgressChanged(this, progress, true);
        }
    }

    /** 宿主 SeekBar 语义回灌入口。 */
    public void onHostStopTrackingTouch() {
        if (mOnSeekBarChangeListener != null) {
            mOnSeekBarChangeListener.onStopTrackingTouch(this);
        }
    }
}
