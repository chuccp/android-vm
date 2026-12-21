package android.text;

/**
 * AOSP 同形 android.text.SpannedString：不可变文本 + span 表的 CharSequence。
 *
 * <p>AOSP 里 SpannedString 继承 SpannableString（实现 Spanned/CharSequence），
 * 用于 TextView.setHint(SpannedString)、资源里的 styled string 等路径。此前
 * 这里只是一个全空 stub（构造器丢弃内容、toString() 返回 null、length()=0），
 * 导致任何用 SpannedString 包装的文案（例如带 AbsoluteSizeSpan 的输入框
 * hint）在下发/绘制时变成空串。
 */
public final class SpannedString extends SpannableString {

    public SpannedString(CharSequence source) {
        super(source);
        copySpansFrom(source);
    }

    private SpannedString(CharSequence source, int start, int end) {
        super(source, start, end);
    }

    private void copySpansFrom(CharSequence source) {
        if (!(source instanceof Spanned)) return;
        Spanned spanned = (Spanned) source;
        int len = length();
        Object[] spans = spanned.getSpans(0, len, Object.class);
        if (spans == null) return;
        for (Object span : spans) {
            if (span == null) continue;
            int start = spanned.getSpanStart(span);
            int end = spanned.getSpanEnd(span);
            int flags = spanned.getSpanFlags(span);
            setSpan(span, start, end, flags);
        }
    }

    public static SpannedString valueOf(CharSequence source) {
        if (source instanceof SpannedString) return (SpannedString) source;
        return new SpannedString(source);
    }

    @Override
    public CharSequence subSequence(int start, int end) {
        return new SpannedString(toString(), start, end);
    }
}