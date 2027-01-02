package android.widget;

import android.content.Context;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.text.InputFilter;
import android.text.TextPaint;
import android.util.AttributeSet;
import android.view.View;
import android.view.MotionEvent;

/**
 * Guest 侧 android.widget.TextView（lib owner）。
 *
 * <p>只维护文本状态；真正的绘制/宿主控件由 UI 桥承接：场景导出把本类节点
 * 作为宿主视图节点下发（合成句柄），宿主侧 createView 物化真实 TextView 后
 * 由 SceneView 把文本推过去。
 */
public class TextView extends View {

    /**
     * 绘制/测量/导出用的文本（已应用 allCaps 变换）。
     *
     * <p>场景帧的 kPropText 与 guest 录制的绘制命令流都读这一份，所以变换必须
     * 落在 mText 上才生效；{@link #getText()} 仍返回调用方传入的原文（AOSP 语义：
     * TransformationMethod 只影响显示，不改 getText 结果）。
     */
    private CharSequence mText = "";
    /** 调用方传入的原文（未经 allCaps 变换）。 */
    private CharSequence mOriginalText = "";
    /** AOSP TextView 的 textAllCaps 标志（api21+ Material 按钮默认 true）。 */
    private boolean mAllCaps;
    private boolean mTextSelectable;
    private boolean mHorizontallyScrolling;
    /**
     * 默认字号：AOSP Theme 的 TextView 默认 textSize 为 14sp。
     * 构造器会按当前 Context 的 DisplayMetrics 折算成像素，避免程序化 new TextView
     * 时使用固定像素值导致与直装字体大小、行高和布局不一致。
     */
    private float mTextSize = 14.0f;
    /**
     * 主题默认文本色。
     *
     * <p>直装里没有显式 textColor 的 TextView 取主题默认色，实测（组件实验室
     * SDK 卡片的网格单元格、ViewFlipper/TextSwitcher 子项）是 #717272；此前
     * guest 默认纯黑，这些文本在桥接侧明显比直装深。Button / EditText / 列表行
     * 在各自子类里覆盖成各自的主题色。
     */
    private int mTextColor = 0xFF717272;
    /** AOSP TextView 的 textColor ColorStateList（setTextColor(ColorStateList) 状态面）。 */
    private android.content.res.ColorStateList mTextColorStateList;
    /** AOSP TextView 高亮色（setHighlightColor/getHighlightColor）。 */
    private int mHighlightColor = 0x6633B5E5;
    /** AOSP TextView 移动方法（setMovementMethod/getMovementMethod）。 */
    private android.text.method.MovementMethod mMovementMethod;
    private int mGravity = 0;
    private int mMaxLines = Integer.MAX_VALUE;
    private int mMinLines = 0;
    private InputFilter[] mFilters = new InputFilter[0];
    private int mMaxWidth = Integer.MAX_VALUE;
    private int mMaxHeight = Integer.MAX_VALUE;
    private int mMinWidth = 0;
    private int mMinHeight = 0;
    private Typeface mTypeface;
    private final TextPaint mTextPaint = new TextPaint();
    /** AOSP 默认 true：行高在 ascent/descent 之外再算 top/bottom 的额外行距。 */
    private boolean mIncludeFontPadding = true;
    /** AOSP TextView.mSpacingAdd/mSpacingMult（setLineSpacing 的布局度量输入）。 */
    private float mSpacingAdd = 0f;
    private float mSpacingMult = 1f;
    /** 最近一次 onMeasure 折行后的行数（TextView.getLineCount/TabLayout 依赖）。 */
    private int mLineCount = 1;
    /** 最近一次 onMeasure 使用的行高（TextView.getLineHeight 依赖）。 */
    private int mLineHeight = 0;

    // AOSP TextView 用 mLayout 缓存折行结果，重复 traversal 时 measure 为 O(1)。
    // 这里按影响折行的输入做键缓存（文本/字号/字体/字距缩放/最大行数/available/
    // includeFontPadding），避免每帧对整棵视图树重新二分测量（跨宿主字体桥往返）。
    private boolean mMeasureCacheValid;
    private String mMeasureCacheText;
    private float mMeasureCacheTextSize;
    private Typeface mMeasureCacheTypeface;
    private float mMeasureCacheTextScaleX;
    private int mMeasureCacheMaxLines;
    private int mMeasureCacheAvailable;
    private boolean mMeasureCacheIncludeFontPadding;
    private int mMeasureCacheLines;
    private int mMeasureCacheLongestLine;
    private int mMeasureCacheLineHeight;

    // 构造期不做宿主绑定：guest fiber 栈上拿不到宿主 JavaVM（HostJavaEnv::Open
    // 拒绝 attach），宿主控件只能由宿主线程侧按场景导出物化（scene 的
    // class_name + createView 路径）。VmHostView 保留给宿主线程上下文使用。
    public TextView(Context context) {
        super(context);
        initDefaultTextSize(context);
    }

    public TextView(Context context, AttributeSet attrs) {
        super(context, attrs);
        initDefaultTextSize(context);
    }

    public TextView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        initDefaultTextSize(context);
    }

    public TextView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        initDefaultTextSize(context);
    }

    private void initDefaultTextSize(Context context) {
        android.util.DisplayMetrics metrics = context == null
                ? null : context.getResources() == null
                        ? null : context.getResources().getDisplayMetrics();
        if (metrics != null) {
            mTextSize = android.util.TypedValue.applyDimension(
                    android.util.TypedValue.COMPLEX_UNIT_SP, 14f, metrics);
        }
        mTextPaint.setTextSize(mTextSize);
        // AOSP TextView 默认样式是 Widget.TextView：textAppearance 取主题
        // textAppearanceSmall，其 textColor 再取 ?attr/textColorTertiary。
        // 直接查询 textColorPrimary 会让普通标签比直装更黑（Material/DeviceDefault
        // 的 Small 文本外观实际是次要/三级色）。
        if (context != null && mTextColor == 0xFF717272) {
            try {
                int themeColor = android.content.VmContext.themeStyleColorAttribute(
                        context, android.R.attr.textViewStyle,
                        android.R.attr.textAppearance, android.R.attr.textColor, 0);
                if (themeColor == 0) {
                    themeColor = android.content.VmContext.themeColorAttribute(
                            context, 0x01010036);
                }
                if (themeColor != 0) {
                    mTextColor = themeColor;
                    mTextPaint.setColor(themeColor);
                }
            } catch (Throwable ignored) {
            }
        }
    }

    /**
     * 文本度量：按 Paint.measureText 取最长行宽、行数取换行数 + 1。
     *
     * <p>不覆写时走 View.onMeasure 的 getDefaultSize，AT_MOST 下会取 specSize，
     * 而父容器给的是剩余空间，wrap_content 文本就塌成 0 高（实证：场景节点
     * bounds=0,0,1080,0，整屏空白）。
     */
    /** 中文/日韩 fallback 字体的行框高度（em）：Noto Sans CJK 直装实测 66px@45px。 */
    private static final float CJK_LINE_HEIGHT_EM = 1.4667f;

    /**
     * 文本是否含 CJK 字符。
     *
     * <p>这些字符在直装里由 fallback 字体渲染，行框比拉丁字体高，直接影响
     * wrap_content 文本的高度与整段布局。
     */
    private static boolean containsCjk(String text) {
        if (text == null) return false;
        for (int i = 0; i < text.length(); i++) {
            final char c = text.charAt(i);
            if (c < 0x2E80) continue;
            if (c <= 0x9FFF
                    || (c >= 0xAC00 && c <= 0xD7AF)
                    || (c >= 0xF900 && c <= 0xFAFF)
                    || (c >= 0xFF00 && c <= 0xFFEF)) {
                return true;
            }
        }
        return false;
    }

    /** 子类附加内容宽度（AOSP TextView/CompoundButton 测量扩展点）。 */
    protected int getExtraContentWidth() {
        return 0;
    }

    /** 子类附加内容高度（与文字块取较大值，不叠加）。 */
    protected int getExtraContentHeight() {
        return 0;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);

        final String text = mText == null ? "" : mText.toString();
        final Paint paint = getPaint();

        // 可用宽度：EXACTLY/AT_MOST 下按约束折行；UNSPECIFIED 保持旧行为（不折行）。
        // 此前只按显式 \n 数行，任何长文本都只算一行高 —— 宿主看到"一行高"就强制
        // 单行且不加省略号，超出部分直接被裁掉（实测状态卡片显示成
        // "NATIVE ABI FAILED · java.lang.E"、"Guest thread comp"）。直装里这些卡片是
        // match_parent + wrap_content，长文本会折行、卡片随之变高。
        final int available = (widthMode == MeasureSpec.UNSPECIFIED)
                ? Integer.MAX_VALUE
                : Math.max(0, widthSize - getPaddingLeft() - getPaddingRight());

        final float textScaleX = paint.getTextScaleX();
        int lines;
        int longestLine;
        final int lineHeight;
        if (mMeasureCacheValid
                && available == mMeasureCacheAvailable
                && mMaxLines == mMeasureCacheMaxLines
                && mIncludeFontPadding == mMeasureCacheIncludeFontPadding
                && mTextSize == mMeasureCacheTextSize
                && mTypeface == mMeasureCacheTypeface
                && textScaleX == mMeasureCacheTextScaleX
                && text.equals(mMeasureCacheText)) {
            lines = mMeasureCacheLines;
            longestLine = mMeasureCacheLongestLine;
            lineHeight = mMeasureCacheLineHeight;
        } else {
            lines = 0;
            longestLine = 0;
            int paraStart = 0;
            for (int i = 0; i <= text.length(); i++) {
                if (i != text.length() && text.charAt(i) != '\n') continue;
                final int paraEnd = i;
                if (paraEnd == paraStart) {
                    lines++; // 空段仍占一行
                } else {
                    final int whole = (int) Math.ceil(
                            paint.measureText(text, paraStart, paraEnd));
                    if (whole <= available) {
                        // 常见路径：整段放得下，只量一次（与旧实现开销相同）。
                        lines++;
                        if (whole > longestLine) longestLine = whole;
                    } else {
                        int start = paraStart;
                        while (start < paraEnd) {
                            int end = fitEnd(paint, text, start, paraEnd, available);
                            if (end <= start) end = start + 1;
                            if (end < paraEnd) {
                                // AOSP 简单断行（BreakStrategy.SIMPLE）：先在放得下的
                                // 最后一个空格后断，整词放不下才按字符断。直装实测
                                // "Guest thread completed" 断成 "Guest thread" /
                                // "completed"；按字符断会得到 "Guest thread complete"，
                                // 行数与宿主 StaticLayout 对不上，wrap_content 卡片的
                                // 高度就会算错（ANDROID API 卡片因此少算一行）。
                                final int space = text.lastIndexOf(' ', end - 1);
                                if (space > start) end = space + 1;
                            }
                            // 行尾空格不计入行宽（AOSP 折行判断同样不计尾随空白）。
                            int widthEnd = end;
                            while (widthEnd > start && text.charAt(widthEnd - 1) == ' ') {
                                widthEnd--;
                            }
                            final int w = (int) Math.ceil(paint.measureText(text, start, widthEnd));
                            if (w > longestLine) longestLine = w;
                            lines++;
                            start = end;
                        }
                    }
                }
                paraStart = i + 1;
            }
            if (lines == 0) lines = 1;
            if (lines > mMaxLines) lines = mMaxLines;
            // 行高按真实字体度量（ascent/descent）计算：固定 1.2 倍在 42px 字号下
            // 只有 51px，而宿主实际行高更大，物化后的 TextView 会互相挤压/裁字。
            final Paint.FontMetricsInt fmi = paint.getFontMetricsInt();
            // AOSP 口径：includeFontPadding=true（默认）时行高取 bottom - top，
            // 否则取 descent - ascent。宿主字体度量桥返回真实 Android FontMetricsInt，
            // 只按 descent - ascent 算会让每行矮掉一份行距（20sp 标题 72 而非 82），
            // 抽屉 header 因此比直装矮 14px、副标题底部被裁。
            final int fontMetricsHeight = mIncludeFontPadding
                    ? fmi.bottom - fmi.top
                    : fmi.descent - fmi.ascent;
            // Minikin 行框按行内实际用到的字体取：中文走 Noto Sans CJK fallback，
            // 行框约 1.4667 em，比拉丁字体(约 1.333 em)高约 10%。宿主字体度量桥只
            // 给主字体（拉丁）的 fmi，于是中文行每行少 5px@15sp：直装行高 66、
            // 桥接 61，行距 146 vs 141，两行即累积 10px（组件实验室行底色与文字
            // 相对直装逐行错开 6–11px）。
            final int fallbackMetricsHeight = containsCjk(text)
                    ? (int) Math.ceil(mTextSize * CJK_LINE_HEIGHT_EM) : 0;
            lineHeight = Math.max(
                    Math.max((int) Math.ceil(mTextSize * 1.2f), fontMetricsHeight),
                    fallbackMetricsHeight);
            mMeasureCacheValid = true;
            mMeasureCacheText = text;
            mMeasureCacheTextSize = mTextSize;
            mMeasureCacheTypeface = mTypeface;
            mMeasureCacheTextScaleX = textScaleX;
            mMeasureCacheMaxLines = mMaxLines;
            mMeasureCacheAvailable = available;
            mMeasureCacheIncludeFontPadding = mIncludeFontPadding;
            mMeasureCacheLines = lines;
            mMeasureCacheLongestLine = longestLine;
            mMeasureCacheLineHeight = lineHeight;
        }
        mLineCount = lines;
        mLineHeight = lineHeight;
        Drawable[] cds = getCompoundDrawables();
        int cdLeft = cds[0] == null ? 0 : Math.max(0, cds[0].getIntrinsicWidth());
        int cdTop = cds[1] == null ? 0 : Math.max(0, cds[1].getIntrinsicHeight());
        int cdRight = cds[2] == null ? 0 : Math.max(0, cds[2].getIntrinsicWidth());
        int cdBottom = cds[3] == null ? 0 : Math.max(0, cds[3].getIntrinsicHeight());
        int cdPad = mCompoundDrawablePadding > 0 ? mCompoundDrawablePadding : 0;
        int cdExtraW = cdLeft + cdRight
                + (cdLeft > 0 ? cdPad : 0) + (cdRight > 0 ? cdPad : 0);
        int cdExtraH = cdTop + cdBottom
                + (cdTop > 0 ? cdPad : 0) + (cdBottom > 0 ? cdPad : 0);
        // 子类扩展内容（如 CompoundButton 的 button drawable）参与 wrap_content
        // 测量：宽度相加，高度取文字块与按钮 drawable 的较大值（AOSP 口径）。
        final int extraContentWidth = getExtraContentWidth();
        final int extraContentHeight = getExtraContentHeight();
        final int desiredWidth = longestLine + cdExtraW + extraContentWidth
                + getPaddingLeft() + getPaddingRight();
        final int contentHeight = Math.max(lines * lineHeight + cdExtraH,
                extraContentHeight);
        final int desiredHeight = contentHeight
                + getPaddingTop() + getPaddingBottom();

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
        // AOSP TextView.onMeasure 末尾会与 suggested minimum 取大：Button 的
        // 48dp 最小高/88dp 最小宽就来自这条路径。此前直接 setMeasuredDimension，
        // 物化成宿主真 Button 后边界只有字高（实测 Network 段按钮被压成一条
        // 细灰条、文字溢出），与直装的 48dp 高按钮完全不同。
        width = Math.max(width, getSuggestedMinimumWidth());
        height = Math.max(height, getSuggestedMinimumHeight());
        // AOSP 末尾通过 resolveSize 收敛：EXACTLY 约束优先于 suggested minimum，
        // 否则显式 layout_width/height 小于 minWidth/minHeight 的控件会被撑大。
        setMeasuredDimension(
                View.resolveSize(Math.max(width, 0), widthMeasureSpec),
                View.resolveSize(Math.max(height, 0), heightMeasureSpec));
    }

    /** 二分查找 [start,end) 内能放进 available 的最长前缀，避免逐字符量测。 */
    private static int fitEnd(Paint paint, String text, int start, int end, int available) {
        int lo = start + 1;
        int hi = end;
        int best = start + 1;
        while (lo <= hi) {
            final int mid = (lo + hi) >>> 1;
            final int w = (int) Math.ceil(paint.measureText(text, start, mid));
            if (w <= available) {
                best = mid;
                lo = mid + 1;
            } else {
                hi = mid - 1;
            }
        }
        return Math.min(best, end);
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
        final CharSequence previous = mOriginalText;
        mOriginalText = text == null ? "" : text;
        mText = transformed(mOriginalText);
        dispatchTextChanged(previous, mOriginalText);
        requestLayout();
        invalidate();
    }

    /** AOSP 同形：BufferType 重载。当前游标/可编辑缓冲模型统一按原文保存。 */
    public void setText(CharSequence text, BufferType type) {
        setText(text);
    }

    /** AOSP 同形：是否允许长按选择文本。 */
    public boolean isTextSelectable() {
        return mTextSelectable;
    }

    public void setTextIsSelectable(boolean selectable) {
        if (mTextSelectable == selectable) return;
        mTextSelectable = selectable;
        invalidate();
    }

    /** AOSP 同形：单行横向滚动/不换行布局开关。 */
    public void setHorizontallyScrolling(boolean whether) {
        if (mHorizontallyScrolling == whether) return;
        mHorizontallyScrolling = whether;
        requestLayout();
        invalidate();
    }

    public boolean getHorizontallyScrolling() {
        return mHorizontallyScrolling;
    }

    /**
     * AOSP 同形：设置是否把文本显示为大写（textAllCaps）。
     *
     * <p>此前 lib 完全没有这个能力：同一份布局直装显示 "SHOW VM DIALOG"、
     * 桥接显示 "Show VM dialog"。变换作用在 {@link #mText} 上，测量宽度、
     * kPropText 导出与 guest 录制的绘制命令流因此一起变化。
     */
    public void setAllCaps(boolean allCaps) {
        if (mAllCaps == allCaps) return;
        mAllCaps = allCaps;
        mText = transformed(mOriginalText);
        requestLayout();
        invalidate();
    }

    public boolean getAllCaps() {
        return mAllCaps;
    }

    public boolean isAllCaps() {
        return mAllCaps;
    }

    private CharSequence transformed(CharSequence source) {
        if (source == null) return "";
        if (!mAllCaps) return source;
        return source.toString().toUpperCase(java.util.Locale.getDefault());
    }

    /**
     * AOSP 同形：按资源 id 设文本。
     *
     * <p>此前这里只写空串、把 resId 丢掉，凡是 {@code setText(R.string.x)} 的
     * 调用点都拿不到文本（控件显示为空）。资源解析走 lib 已有的
     * {@code Resources.getString(int)} → VM 资源缝；解析不到时回退空串。
     */
    public void setText(int resId) {
        CharSequence resolved = "";
        final android.content.Context context = getContext();
        if (context != null && context.getResources() != null) {
            try {
                String value = context.getResources().getString(resId);
                if (value != null) resolved = value;
            } catch (RuntimeException e) {
                // 资源缺失/越界时保持空串，不影响布局。
            }
        }
        setText(resolved);
    }

    /** AOSP 同形：返回调用方设置的原文，不受 allCaps 变换影响。 */
    public CharSequence getText() {
        // AOSP：TextView 构造即带空文本，getText() 永不返回 null（EditText 同理），
        // 大量调用方直接 getText().toString() / getText().length()。
        if (mOriginalText == null) {
            mOriginalText = "";
            if (mText == null) mText = "";
        }
        return mOriginalText;
    }

    /** AOSP 同形：TextView.length() 等价于 getText().length()。 */
    public int length() {
        return getText().length();
    }

    /** AOSP 同形：单参重载按 SP 解释（代码里 setTextSize(15) 即 15sp）。 */
    public void setTextSize(float size) {
        setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, size);
    }

    /**
     * AOSP 同形：按 unit 折算成像素后存储。
     *
     * <p>此前两个重载都直接把入参当像素写进 mTextSize。XML inflate 传的是已折算
     * 好的 PX，所以界面文字正常；而代码里按 SP 语义调用（RecyclerView 适配器
     * {@code setTextSize(15)} / {@code setTextSize(11)}）就被当成 15px、11px，
     * 实测列表行只剩碎片笔画。这里按 TypedValue.applyDimension 折算。
     */
    public void setTextSize(int unit, float size) {
        android.util.DisplayMetrics metrics = getContext() == null
                ? null : getContext().getResources().getDisplayMetrics();
        mTextSize = metrics == null ? size
                : android.util.TypedValue.applyDimension(unit, size, metrics);
        mTextPaint.setTextSize(mTextSize);
        requestLayout();
        invalidate();
    }

    /** AOSP 同形：是否把字体上下额外留白算进行高。 */
    public void setIncludeFontPadding(boolean includepad) {
        if (mIncludeFontPadding != includepad) {
            mIncludeFontPadding = includepad;
            requestLayout();
            invalidate();
        }
    }

    public boolean getIncludeFontPadding() {
        return mIncludeFontPadding;
    }

    public float getTextSize() {
        return mTextSize;
    }

    public void setTextColor(int color) {
        mTextColor = color;
        mTextColorStateList = null;
        invalidate();
    }

    /** AOSP TextView.setTextColor(ColorStateList)：保存状态配色并取当前状态色。 */
    public void setTextColor(android.content.res.ColorStateList colors) {
        mTextColorStateList = colors;
        if (colors != null) {
            mTextColor = colors.getColorForState(getDrawableState(), colors.getDefaultColor());
        } else {
            mTextColor = 0xFF717272;
        }
        invalidate();
    }

    // AOSP TextView.drawableStateChanged：selected/enabled 等状态变化后按状态配色表
    // 重取文字颜色（底部导航选中项加深等 selector 文本色）。
    @Override
    protected void drawableStateChanged() {
        super.drawableStateChanged();
        if (mTextColorStateList != null) {
            int color = mTextColorStateList.getColorForState(
                    getDrawableState(), mTextColorStateList.getDefaultColor());
            if (color != mTextColor) {
                mTextColor = color;
                invalidate();
            }
        }
    }

    public android.content.res.ColorStateList getTextColors() {
        if (mTextColorStateList != null) return mTextColorStateList;
        return android.content.res.ColorStateList.valueOf(mTextColor);
    }

    public int getCurrentTextColor() {
        return mTextColor;
    }

    /**
     * AOSP TextView.setHighlightColor：选中文本的高亮底色。
     *
     * <p>缺省值对齐 AOSP 主题默认 linkTextHighlightColor（0x6633B5E5）。本 VM 不做
     * 选区绘制，状态照常保存，宿主侧若需要可从 getter 取。
     */
    public void setHighlightColor(int color) {
        if (mHighlightColor != color) {
            mHighlightColor = color;
            invalidate();
        }
    }

    public int getHighlightColor() {
        return mHighlightColor;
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

    /** AOSP TextView.setLines：固定行数 = maxLines 与 minLines 同时设为 lines。 */
    public void setLines(int lines) {
        setMaxLines(lines);
        setMinLines(lines);
    }

    public void setMinLines(int minLines) {
        if (mMinLines != minLines) {
            mMinLines = minLines;
            requestLayout();
            invalidate();
        }
    }

    public int getMinLines() {
        return mMinLines;
    }

    /** AOSP TextView 的 ems 约束（setMaxEms/getMaxEms/setMinEms/getMinEms）。 */
    private int mMaxEms = -1;
    private int mMinEms = -1;
    /** AOSP TextView 字距（setLetterSpacing/getLetterSpacing，单位 em）。 */
    private float mLetterSpacing = 0f;

    public void setMaxEms(int maxEms) {
        if (mMaxEms != maxEms) {
            mMaxEms = maxEms;
            requestLayout();
            invalidate();
        }
    }

    public int getMaxEms() {
        return mMaxEms;
    }

    public void setMinEms(int minEms) {
        if (mMinEms != minEms) {
            mMinEms = minEms;
            requestLayout();
            invalidate();
        }
    }

    public int getMinEms() {
        return mMinEms;
    }

    public void setLetterSpacing(float letterSpacing) {
        if (mLetterSpacing != letterSpacing) {
            mLetterSpacing = letterSpacing;
            invalidate();
        }
    }

    public float getLetterSpacing() {
        return mLetterSpacing;
    }

    public void setSingleLine() {
        setSingleLine(true);
    }

    public void setSingleLine(boolean singleLine) {
        setMaxLines(singleLine ? 1 : Integer.MAX_VALUE);
        requestLayout();
        invalidate();
    }

    /** AOSP TextView.getBaseline：单行/首行文本基线（相对视图顶边）。 */
    @Override
    public int getBaseline() {
        final Paint.FontMetricsInt fmi = getPaint().getFontMetricsInt();
        return getPaddingTop() - fmi.ascent;
    }

    /** AOSP TextView.getLineCount：返回 Layout 折行后的行数。 */
    public int getLineCount() {
        return mLineCount;
    }

    /** AOSP TextView.getLineHeight：返回当前字号下的行高像素。 */
    public int getLineHeight() {
        if (mLineHeight > 0) return mLineHeight;
        final Paint.FontMetricsInt fmi = getPaint().getFontMetricsInt();
        final int metricsHeight = mIncludeFontPadding
                ? fmi.bottom - fmi.top
                : fmi.descent - fmi.ascent;
        final int cjkHeight = containsCjk(mText == null ? "" : mText.toString())
                ? (int) Math.ceil(mTextSize * CJK_LINE_HEIGHT_EM) : 0;
        return Math.max(Math.max((int) Math.ceil(mTextSize * 1.2f), metricsHeight),
                cjkHeight);
    }

    /**
     * AOSP TextView.getLayout：按当前宽度与画笔即时构建一份布局。
     *
     * <p>此前恒返回 null，任何按 Layout 做坐标→偏移映射的调用方（LinkMovementMethod
     * 等）都拿不到排版信息。布局按需构建、不缓存：文本/宽度变化后自然拿到新结果。
     * 视图尚未测量（宽度 0）时按不折行处理。
     */
    public android.text.Layout getLayout() {
        int width = getWidth() - getPaddingLeft() - getPaddingRight();
        if (width <= 0) width = Integer.MAX_VALUE / 2;
        CharSequence text = mText == null ? "" : mText;
        return new android.text.StaticLayout(text, mTextPaint, width,
                android.text.Layout.Alignment.ALIGN_NORMAL, mSpacingMult, mSpacingAdd,
                mIncludeFontPadding);
    }

    /**
     * AOSP TextView.setMovementMethod：设置移动方法（链接点击/滚动/光标）。
     *
     * <p>文本是 Spannable 时按 AOSP 调 {@code initialize}。
     */
    public void setMovementMethod(android.text.method.MovementMethod movement) {
        if (mMovementMethod == movement) return;
        mMovementMethod = movement;
        if (movement != null && mText instanceof android.text.Spannable) {
            movement.initialize(this, (android.text.Spannable) mText);
        }
        invalidate();
    }

    public android.text.method.MovementMethod getMovementMethod() {
        return mMovementMethod;
    }

    public InputFilter[] getFilters() {
        return mFilters == null ? new InputFilter[0] : mFilters;
    }

    public void setFilters(InputFilter[] filters) {
        if (filters == null) {
            throw new IllegalArgumentException("filters cannot be null.");
        }
        for (InputFilter f : filters) {
            if (f == null) throw new IllegalArgumentException("filters cannot contain null values");
        }
        mFilters = filters;
    }

    public void setMaxWidth(int maxPixels) {
        mMaxWidth = maxPixels;
        requestLayout();
        invalidate();
    }

    public int getMaxWidth() {
        return mMaxWidth;
    }

    public void setMaxHeight(int maxPixels) {
        mMaxHeight = maxPixels;
        requestLayout();
        invalidate();
    }

    public int getMaxHeight() {
        return mMaxHeight;
    }

    public void setMinWidth(int minPixels) {
        mMinWidth = minPixels;
        requestLayout();
        invalidate();
    }

    public int getMinWidth() {
        return mMinWidth;
    }

    public void setMinHeight(int minPixels) {
        mMinHeight = minPixels;
        requestLayout();
        invalidate();
    }

    public int getMinHeight() {
        return mMinHeight;
    }

    /** Hidden framework API used by template/rich-text code paths. */
    public void setHeight(int pixels) {
        setMinHeight(pixels);
        setMaxHeight(pixels);
    }

    /** Hidden framework API used by template/rich-text code paths. */
    public void setWidth(int pixels) {
        setMinWidth(pixels);
        setMaxWidth(pixels);
    }

    public void setTypeface(Typeface typeface) {
        mTypeface = typeface;
        mTextPaint.setTypeface(typeface);
    }

    public void setTypeface(Typeface typeface, int style) {
        setTypeface(Typeface.create(typeface, style));
    }

    public Typeface getTypeface() {
        return mTypeface;
    }

    public TextPaint getPaint() {
        mTextPaint.setTextSize(mTextSize);
        mTextPaint.setTypeface(mTypeface);
        return mTextPaint;
    }

    /** AOSP TextView.getPaintFlags()/setPaintFlags()：转发到底层 TextPaint。 */
    public int getPaintFlags() {
        return mTextPaint.getFlags();
    }

    public void setPaintFlags(int flags) {
        if (mTextPaint.getFlags() != flags) {
            mTextPaint.setFlags(flags);
            invalidate();
        }
    }

    protected CharSequence mHint = "";
    private int mHintTextColor = 0;

    public void setHint(CharSequence hint) {
        mHint = hint == null ? "" : hint;
        requestLayout();
        invalidate();
    }

    /** AOSP TextView.setHint(int)：按资源 ID 设置提示文案（走 View 所属 Context 的资源）。 */
    public void setHint(int resid) {
        if (resid != 0) {
            android.content.res.Resources res = getResources();
            if (res == null) res = android.content.res.Resources.getSystem();
            if (res != null) {
                try {
                    CharSequence hint = res.getText(resid);
                    setHint(hint);
                    return;
                } catch (RuntimeException e) {
                }
            }
            mHint = "";
        } else {
            mHint = "";
        }
        requestLayout();
        invalidate();
    }

    /** AOSP @hide 布局性能提示；VM 视口/布局按统一路径执行，接收并忽略。 */
    public void setLocalePreferredLineHeightForMinimumUsed(boolean value) {
    }

    public CharSequence getHint() {
        return mHint == null ? "" : mHint;
    }

    public void setHintTextColor(int color) {
        mHintTextColor = color;
        invalidate();
    }

    public void setHintTextColor(android.content.res.ColorStateList colors) {
        if (colors != null) mHintTextColor = colors.getDefaultColor();
        invalidate();
    }

    public final int getHintTextColor() {
        return mHintTextColor;
    }

    public final android.content.res.ColorStateList getHintTextColors() {
        return android.content.res.ColorStateList.valueOf(mHintTextColor);
    }

    private android.text.TextUtils$TruncateAt mEllipsize;
    public void setEllipsize(android.text.TextUtils$TruncateAt ellipsize) {
        if (mEllipsize != ellipsize) {
            mEllipsize = ellipsize;
            requestLayout();
            invalidate();
        }
    }
    public android.text.TextUtils$TruncateAt getEllipsize() {
        return mEllipsize;
    }

    /** AOSP TextView marquee 重复次数；-1 表示无限循环。 */
    private int mMarqueeRepeatLimit = -1;

    public void setMarqueeRepeatLimit(int marqueeLimit) {
        mMarqueeRepeatLimit = marqueeLimit;
        invalidate();
    }

    public int getMarqueeRepeatLimit() {
        return mMarqueeRepeatLimit;
    }

    public void setLineSpacing(float add, float mult) {
        if (mSpacingAdd != add || mSpacingMult != mult) {
            mSpacingAdd = add;
            mSpacingMult = mult <= 0f ? 1f : mult;
            requestLayout();
            invalidate();
        }
    }

    public float getLineSpacingExtra() {
        return mSpacingAdd;
    }

    public float getLineSpacingMultiplier() {
        return mSpacingMult;
    }

    /** AOSP API 28：fallback 字体行距开关。 */
    private boolean mFallbackLineSpacing = true;

    public void setFallbackLineSpacing(boolean enabled) {
        if (mFallbackLineSpacing != enabled) {
            mFallbackLineSpacing = enabled;
            requestLayout();
            invalidate();
        }
    }

    public boolean isFallbackLineSpacing() {
        return mFallbackLineSpacing;
    }

    /**
     * AOSP TextView.onTouchEvent：滚动/链接移动方法优先消费触摸；
     * ClickableSpan 由 LinkMovementMethod 在 UP 时按 Layout 坐标命中回调。
     */
    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (event == null) return false;
        final boolean superResult = super.onTouchEvent(event);
        if (!mEnabled) return superResult;
        final int action = event.getActionMasked();
        boolean handled = false;
        if (mMovementMethod != null && mText instanceof android.text.Spannable
                && action != MotionEvent.ACTION_CANCEL) {
            handled = mMovementMethod.onTouchEvent(
                    this, (android.text.Spannable) mText, event);
        }
        return handled || superResult;
    }

    public interface OnEditorActionListener {
        boolean onEditorAction(TextView v, int actionId, android.view.KeyEvent event);
    }

    private OnEditorActionListener mOnEditorActionListener;

    public void setOnEditorActionListener(OnEditorActionListener listener) {
        mOnEditorActionListener = listener;
    }

    public boolean onEditorAction(int actionId, android.view.KeyEvent event) {
        if (mOnEditorActionListener != null) {
            return mOnEditorActionListener.onEditorAction(this, actionId, event);
        }
        return false;
    }

    /** AOSP TextView 输入类型（InputType.*）与 TransformationMethod 状态面。 */
    private int mInputType;
    private android.text.method.KeyListener mKeyListener;
    private android.text.method.TransformationMethod mTransformationMethod;

    public void setKeyListener(android.text.method.KeyListener input) {
        mKeyListener = input;
        if (input != null) mInputType = input.getInputType();
    }

    public android.text.method.KeyListener getKeyListener() {
        return mKeyListener;
    }

    private int mSelectionStart;
    private int mSelectionEnd;

    public int getSelectionStart() {
        int len = getText() == null ? 0 : getText().length();
        return Math.max(0, Math.min(mSelectionStart, len));
    }

    public int getSelectionEnd() {
        int len = getText() == null ? 0 : getText().length();
        return Math.max(0, Math.min(mSelectionEnd, len));
    }

    public boolean hasSelection() {
        return getSelectionEnd() > getSelectionStart();
    }

    public void setSelection(int index) {
        setSelection(index, index);
    }

    public void setSelection(int start, int stop) {
        int len = getText() == null ? 0 : getText().length();
        start = Math.max(0, Math.min(start, len));
        stop = Math.max(0, Math.min(stop, len));
        mSelectionStart = start;
        mSelectionEnd = stop;
        onSelectionChanged(start, stop);
        invalidate();
    }

    public void extendSelection(int index) {
        setSelection(mSelectionStart, index);
    }

    public void selectAll() {
        setSelection(0, getText() == null ? 0 : getText().length());
    }

    protected void onSelectionChanged(int selStart, int selEnd) {
    }

    private int mBreakStrategy;
    private int mJustificationMode;
    private int mHyphenationFrequency;
    private boolean mShowSoftInputOnFocus = true;
    private boolean mSelectAllOnFocus;
    private boolean mCursorVisible = true;
    private int mAutoSizeTextType;
    private int mAutoSizeMinTextSize;
    private int mAutoSizeMaxTextSize;
    private int mAutoSizeStepGranularity = -1;

    public int getBreakStrategy() { return mBreakStrategy; }
    public void setBreakStrategy(int breakStrategy) { mBreakStrategy = breakStrategy; }
    public int getJustificationMode() { return mJustificationMode; }
    public void setJustificationMode(int justificationMode) { mJustificationMode = justificationMode; }
    public int getHyphenationFrequency() { return mHyphenationFrequency; }
    public void setHyphenationFrequency(int hyphenationFrequency) { mHyphenationFrequency = hyphenationFrequency; }
    public boolean getShowSoftInputOnFocus() { return mShowSoftInputOnFocus; }
    public void setShowSoftInputOnFocus(boolean show) { mShowSoftInputOnFocus = show; }
    public void setCursorVisible(boolean visible) { mCursorVisible = visible; }
    public boolean isCursorVisible() { return mCursorVisible; }
    public void setSelectAllOnFocus(boolean selectAllOnFocus) { mSelectAllOnFocus = selectAllOnFocus; }
    public boolean getSelectAllOnFocus() { return mSelectAllOnFocus; }
    public void setAutoSizeTextTypeWithDefaults(int autoSizeTextType) { mAutoSizeTextType = autoSizeTextType; }
    public void setAutoSizeTextTypeUniformWithConfiguration(int autoSizeMinTextSize,
            int autoSizeMaxTextSize, int autoSizeStepGranularity, int unit) {
        mAutoSizeMinTextSize = autoSizeMinTextSize;
        mAutoSizeMaxTextSize = autoSizeMaxTextSize;
        mAutoSizeStepGranularity = autoSizeStepGranularity;
        mAutoSizeTextType = 1;
    }
    public void setAutoSizeTextTypeUniformWithPresetSizes(int[] presetSizes, int unit) {
        if (presetSizes != null && presetSizes.length > 0) mAutoSizeTextType = 1;
    }
    public int getAutoSizeMinTextSize() { return mAutoSizeMinTextSize; }
    public int getAutoSizeMaxTextSize() { return mAutoSizeMaxTextSize; }
    public int getAutoSizeStepGranularity() { return mAutoSizeStepGranularity; }
    public int getAutoSizeTextType() { return mAutoSizeTextType; }
    public void setTextAppearance(int resId) { setTextAppearance(getContext(), resId); }
    public void setTextAppearance(Context context, int resId) { }

    public void setInputType(int type) {
        mInputType = type;
    }

    public int getInputType() {
        return mInputType;
    }

    public void setRawInputType(int type) {
        mInputType = type;
    }

    public void setTransformationMethod(android.text.method.TransformationMethod method) {
        mTransformationMethod = method;
    }

    public android.text.method.TransformationMethod getTransformationMethod() {
        return mTransformationMethod;
    }

    public void setImeOptions(int imeOptions) {
    }

    public int getImeOptions() {
        return 0;
    }

    public void setImeActionLabel(CharSequence label, int actionId) {
    }

    // ---- Compound drawables (AOSP TextView semantics) ----
    // AOSP guarantees getCompoundDrawables()/getCompoundDrawablesRelative()
    // never return null: callers (including guest subclasses' onDraw) index
    // the returned array directly. Keep the live 4-element backing arrays so
    // set* followed by get* is stable, and apply intrinsic bounds on set.

    private Drawable[] mCompoundDrawables;
    private Drawable[] mCompoundDrawablesRelative;
    private int mCompoundDrawablePadding;
    private int mCompoundDrawableTintColor;

    public void setCompoundDrawableTintColor(int color) {
        mCompoundDrawableTintColor = color;
    }

    public int getCompoundDrawableTintColor() {
        return mCompoundDrawableTintColor;
    }

    private static Drawable[] newCompoundDrawables() {
        return new Drawable[4];
    }

    private static void applyCompoundDrawableBounds(Drawable d) {
        if (d != null) {
            d.setBounds(0, 0, d.getIntrinsicWidth(), d.getIntrinsicHeight());
        }
    }

    public Drawable[] getCompoundDrawables() {
        if (mCompoundDrawables == null) {
            mCompoundDrawables = newCompoundDrawables();
        }
        return mCompoundDrawables;
    }

    public Drawable[] getCompoundDrawablesRelative() {
        if (mCompoundDrawablesRelative == null) {
            mCompoundDrawablesRelative = newCompoundDrawables();
        }
        return mCompoundDrawablesRelative;
    }

    public void setCompoundDrawables(Drawable left, Drawable top, Drawable right, Drawable bottom) {
        applyCompoundDrawableBounds(left);
        applyCompoundDrawableBounds(top);
        applyCompoundDrawableBounds(right);
        applyCompoundDrawableBounds(bottom);
        if (mCompoundDrawables == null) {
            mCompoundDrawables = newCompoundDrawables();
        }
        mCompoundDrawables[0] = left;
        mCompoundDrawables[1] = top;
        mCompoundDrawables[2] = right;
        mCompoundDrawables[3] = bottom;
    }

    public void setCompoundDrawablesRelative(Drawable start, Drawable top, Drawable end, Drawable bottom) {
        applyCompoundDrawableBounds(start);
        applyCompoundDrawableBounds(top);
        applyCompoundDrawableBounds(end);
        applyCompoundDrawableBounds(bottom);
        if (mCompoundDrawablesRelative == null) {
            mCompoundDrawablesRelative = newCompoundDrawables();
        }
        mCompoundDrawablesRelative[0] = start;
        mCompoundDrawablesRelative[1] = top;
        mCompoundDrawablesRelative[2] = end;
        mCompoundDrawablesRelative[3] = bottom;
        // Keep the absolute array in sync for LTR consumers of getCompoundDrawables().
        if (mCompoundDrawables == null) {
            mCompoundDrawables = newCompoundDrawables();
        }
        mCompoundDrawables[0] = start;
        mCompoundDrawables[1] = top;
        mCompoundDrawables[2] = end;
        mCompoundDrawables[3] = bottom;
    }

    public void setCompoundDrawablesWithIntrinsicBounds(Drawable left, Drawable top, Drawable right, Drawable bottom) {
        setCompoundDrawables(left, top, right, bottom);
    }

    public void setCompoundDrawablesWithIntrinsicBounds(int left, int top, int right, int bottom) {
        setCompoundDrawables(left != 0 ? getContext().getDrawable(left) : null,
                top != 0 ? getContext().getDrawable(top) : null,
                right != 0 ? getContext().getDrawable(right) : null,
                bottom != 0 ? getContext().getDrawable(bottom) : null);
    }

    public void setCompoundDrawablesRelativeWithIntrinsicBounds(Drawable start, Drawable top, Drawable end, Drawable bottom) {
        setCompoundDrawablesRelative(start, top, end, bottom);
    }

    public void setCompoundDrawablesRelativeWithIntrinsicBounds(int start, int top, int end, int bottom) {
        setCompoundDrawablesRelative(start != 0 ? getContext().getDrawable(start) : null,
                top != 0 ? getContext().getDrawable(top) : null,
                end != 0 ? getContext().getDrawable(end) : null,
                bottom != 0 ? getContext().getDrawable(bottom) : null);
    }

    public void setCompoundDrawablePadding(int pad) {
        mCompoundDrawablePadding = pad;
    }

    public int getCompoundDrawablePadding() {
        return mCompoundDrawablePadding;
    }

    // ---- AOSP TextView 内边距/总内边距语义 ----
    // 供 TextView.onTouchEvent（点击链接/选择文本命中）及上层布局按文字可视
    // 区域换算坐标；缺失时调用方会因 NoSuchMethodError 中断整个触摸/滚动链路。
    public int getCompoundPaddingLeft() {
        int padding = getPaddingLeft();
        Drawable[] cds = mCompoundDrawables;
        if (cds != null && cds[0] != null) {
            padding += Math.max(0, cds[0].getIntrinsicWidth()) + mCompoundDrawablePadding;
        }
        return padding;
    }

    public int getCompoundPaddingRight() {
        int padding = getPaddingRight();
        Drawable[] cds = mCompoundDrawables;
        if (cds != null && cds[2] != null) {
            padding += Math.max(0, cds[2].getIntrinsicWidth()) + mCompoundDrawablePadding;
        }
        return padding;
    }

    public int getCompoundPaddingTop() {
        int padding = getPaddingTop();
        Drawable[] cds = mCompoundDrawables;
        if (cds != null && cds[1] != null) {
            padding += Math.max(0, cds[1].getIntrinsicHeight()) + mCompoundDrawablePadding;
        }
        return padding;
    }

    public int getCompoundPaddingBottom() {
        int padding = getPaddingBottom();
        Drawable[] cds = mCompoundDrawables;
        if (cds != null && cds[3] != null) {
            padding += Math.max(0, cds[3].getIntrinsicHeight()) + mCompoundDrawablePadding;
        }
        return padding;
    }

    public int getExtendedPaddingTop() {
        return getCompoundPaddingTop();
    }

    public int getExtendedPaddingBottom() {
        return getCompoundPaddingBottom();
    }

    private int getVerticalOffset(boolean forceNormal) {
        return 0;
    }

    public int getTotalPaddingLeft() {
        return getCompoundPaddingLeft();
    }

    public int getTotalPaddingRight() {
        return getCompoundPaddingRight();
    }

    public int getTotalPaddingTop() {
        return getExtendedPaddingTop() + getVerticalOffset(true);
    }

    public int getTotalPaddingBottom() {
        return getExtendedPaddingBottom() + getVerticalOffset(false);
    }

    public enum BufferType {


        NORMAL, SPANNABLE, EDITABLE;
    }
}
