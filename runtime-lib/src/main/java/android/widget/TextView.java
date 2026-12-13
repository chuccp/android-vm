package android.widget;

import android.content.Context;
import android.graphics.Paint;
import android.util.AttributeSet;
import android.view.View;

/**
 * Guest 侧 android.widget.TextView（lib owner）。
 *
 * <p>只维护文本状态；真正的绘制/宿主控件由 UI 桥承接：场景导出把本类节点
 * 作为宿主视图节点下发（合成句柄），宿主侧 createView 物化真实 TextView 后
 * 由 GuestSceneView 把文本推过去。
 */
public class TextView extends View {

    private CharSequence mText = "";
    private float mTextSize = 42.0f;
    private int mTextColor = 0xFF000000;
    private int mGravity = 0;
    private int mMaxLines = Integer.MAX_VALUE;
    private Object mTypeface;

    // 构造期不做宿主绑定：guest fiber 栈上拿不到宿主 JavaVM（HostJavaEnv::Open
    // 拒绝 attach），宿主控件只能由宿主线程侧按场景导出物化（scene 的
    // class_name + createView 路径）。VmHostView 保留给宿主线程上下文使用。
    public TextView(Context context) {
        super(context);
    }

    public TextView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public TextView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public TextView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    /**
     * 文本度量：按 Paint.measureText 取最长行宽、行数取换行数 + 1。
     *
     * <p>不覆写时走 View.onMeasure 的 getDefaultSize，AT_MOST 下会取 specSize，
     * 而父容器给的是剩余空间，wrap_content 文本就塌成 0 高（实证：场景节点
     * bounds=0,0,1080,0，整屏空白）。
     */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);

        final String text = mText == null ? "" : mText.toString();
        final Paint paint = new Paint();
        paint.setTextSize(mTextSize);

        int lines = 1;
        int longestLine = 0;
        int lineStart = 0;
        for (int i = 0; i <= text.length(); i++) {
            if (i == text.length() || text.charAt(i) == '\n') {
                int lineWidth = (int) Math.ceil(paint.measureText(text, lineStart, i));
                if (lineWidth > longestLine) longestLine = lineWidth;
                if (i < text.length()) lines++;
                lineStart = i + 1;
            }
        }
        // 行高按真实字体度量（ascent/descent）计算：固定 1.2 倍在 42px 字号下
        // 只有 51px，而宿主实际行高更大，物化后的 TextView 会互相挤压/裁字。
        final Paint.FontMetricsInt fmi = paint.getFontMetricsInt();
        final int lineHeight = Math.max((int) Math.ceil(mTextSize * 1.2f),
                fmi.descent - fmi.ascent);
        final int desiredWidth = longestLine + getPaddingLeft() + getPaddingRight();
        final int desiredHeight = lines * lineHeight + getPaddingTop() + getPaddingBottom();

        int width;
        if (widthMode == MeasureSpec.EXACTLY) {
            width = widthSize;
        } else if (widthMode == MeasureSpec.AT_MOST) {
            width = Math.min(desiredWidth, widthSize);
        } else {
            width = desiredWidth;
        }

        int height;
        if (heightMode == MeasureSpec.EXACTLY) {
            height = heightSize;
        } else if (heightMode == MeasureSpec.AT_MOST) {
            height = Math.min(desiredHeight, heightSize);
        } else {
            height = desiredHeight;
        }
        setMeasuredDimension(Math.max(width, 0), Math.max(height, 0));
    }

    private java.util.ArrayList<android.text.TextWatcher> mTextWatchers;

    /** AOSP 同形：文本变化监听（直跑线夹具以 lambda 实现 TextWatcher）。 */
    public void addTextChangedListener(android.text.TextWatcher watcher) {
        if (watcher == null) return;
        if (mTextWatchers == null) {
            mTextWatchers = new java.util.ArrayList<>();
        }
        mTextWatchers.add(watcher);
    }

    public void removeTextChangedListener(android.text.TextWatcher watcher) {
        if (mTextWatchers != null) mTextWatchers.remove(watcher);
    }

    private void dispatchTextChanged(CharSequence previous, CharSequence current) {
        if (mTextWatchers == null || mTextWatchers.isEmpty()) return;
        final CharSequence before = previous == null ? "" : previous;
        final CharSequence after = current == null ? "" : current;
        final android.text.SpannableStringBuilder editable =
                new android.text.SpannableStringBuilder(after);
        for (int i = 0; i < mTextWatchers.size(); i++) {
            android.text.TextWatcher watcher = mTextWatchers.get(i);
            if (watcher == null) continue;
            watcher.beforeTextChanged(before, 0, before.length(), after.length());
            watcher.onTextChanged(after, 0, before.length(), after.length());
            watcher.afterTextChanged(editable);
        }
    }

    /**
     * AOSP 同形：设置文本后必须请求重新测量。
     *
     * <p>此前只写字段，父容器仍按旧（空文本）高度排版：抽屉 header 容器实测
     * 高度 192 = padding 120 + 标题 72，副标题 47 完全没进父容器测量，于是
     * header 比直装矮 74px、副标题被切。任何"测量后才设文本"的组件都受影响。
     */
    public void setText(CharSequence text) {
        final CharSequence previous = mText;
        mText = text == null ? "" : text;
        dispatchTextChanged(previous, mText);
        requestLayout();
        invalidate();
    }

    public void setText(int resId) {
        mText = "";
    }

    public CharSequence getText() {
        return mText;
    }

    public void setTextSize(float size) {
        mTextSize = size;
        requestLayout();
        invalidate();
    }

    public void setTextSize(int unit, float size) {
        mTextSize = size;
    }

    public float getTextSize() {
        return mTextSize;
    }

    public void setTextColor(int color) {
        mTextColor = color;
    }

    public int getCurrentTextColor() {
        return mTextColor;
    }

    public void setGravity(int gravity) {
        mGravity = gravity;
    }

    public int getGravity() {
        return mGravity;
    }

    public void setMaxLines(int maxLines) {
        mMaxLines = maxLines;
    }

    public int getMaxLines() {
        return mMaxLines;
    }

    public void setTypeface(Object typeface) {
        mTypeface = typeface;
    }

    public Object getTypeface() {
        return mTypeface;
    }

    public void setHint(CharSequence hint) {
    }

    public void setEllipsize(Object ellipsize) {
    }

    public void setLineSpacing(float add, float mult) {
    }
}
