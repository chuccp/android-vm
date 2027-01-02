package android.text;

/**
 * Guest 侧 android.text.SpannableStringBuilder（lib owner）。
 *
 * <p>最小可变文本实现：StringBuilder 承载字符，供 TextWatcher 回调与
 * setText(CharSequence) 的 Editable 面使用（不做 span 模型）。
 */
public class SpannableStringBuilder implements Editable {

    private final StringBuilder mText;
    private final java.util.ArrayList<Object> mSpans = new java.util.ArrayList<>();
    private final java.util.ArrayList<int[]> mSpanRange = new java.util.ArrayList<>();

    public SpannableStringBuilder() {
        mText = new StringBuilder();
    }

    public SpannableStringBuilder(CharSequence text) {
        mText = new StringBuilder(text == null ? "" : text.toString());
        if (text instanceof Spanned) {
            Spanned sp = (Spanned) text;
            Object[] spans = sp.getSpans(0, text.length(), Object.class);
            if (spans != null) {
                for (Object span : spans) {
                    if (span != null) {
                        setSpan(span, sp.getSpanStart(span), sp.getSpanEnd(span),
                                sp.getSpanFlags(span));
                    }
                }
            }
        }
    }

    @Override
    public int length() {
        return mText.length();
    }

    @Override
    public char charAt(int index) {
        return mText.charAt(index);
    }

    @Override
    public CharSequence subSequence(int start, int end) {
        return new SpannableString(this, start, end);
    }

    @Override
    public SpannableStringBuilder replace(int st, int en, CharSequence text) {
        int from = Math.max(Math.min(st, en), 0);
        int to = Math.min(Math.max(st, en), mText.length());
        mText.replace(from, to, text == null ? "" : text.toString());
        return this;
    }

    @Override
    public SpannableStringBuilder insert(int where, CharSequence text) {
        int at = Math.max(Math.min(where, mText.length()), 0);
        mText.insert(at, text == null ? "" : text.toString());
        return this;
    }

    @Override
    public Editable delete(int st, int en) {
        int from = Math.max(Math.min(st, en), 0);
        int to = Math.min(Math.max(st, en), mText.length());
        mText.delete(from, to);
        return this;
    }

    @Override
    public SpannableStringBuilder append(CharSequence text) {
        mText.append(text == null ? "" : text.toString());
        return this;
    }

    public SpannableStringBuilder append(char c) {
        mText.append(c);
        return this;
    }

    public SpannableStringBuilder append(CharSequence text, int start, int end) {
        if (text == null) text = "";
        int from = Math.max(Math.min(start, end), 0);
        int to = Math.min(Math.max(start, end), text.length());
        mText.append(text.subSequence(from, to).toString());
        return this;
    }

    @Override
    public void clear() {
        mText.setLength(0);
    }

    @Override
    public void setSpan(Object what, int start, int end, int flags) {
        if (what == null) return;
        int s = Math.max(0, Math.min(start, mText.length()));
        int e = Math.max(s, Math.min(end, mText.length()));
        for (int i = 0; i < mSpans.size(); i++) {
            if (mSpans.get(i) == what) {
                mSpanRange.get(i)[0] = s;
                mSpanRange.get(i)[1] = e;
                return;
            }
        }
        mSpans.add(what);
        mSpanRange.add(new int[]{s, e});
    }

    @Override
    public void removeSpan(Object what) {
        if (what == null) return;
        for (int i = mSpans.size() - 1; i >= 0; i--) {
            if (mSpans.get(i) == what) {
                mSpans.remove(i);
                mSpanRange.remove(i);
            }
        }
    }

    @Override
    public int getSpanStart(Object tag) {
        for (int i = 0; i < mSpans.size(); i++) {
            if (mSpans.get(i) == tag) return mSpanRange.get(i)[0];
        }
        return -1;
    }

    @Override
    public int getSpanEnd(Object tag) {
        for (int i = 0; i < mSpans.size(); i++) {
            if (mSpans.get(i) == tag) return mSpanRange.get(i)[1];
        }
        return -1;
    }

    @Override
    public int getSpanFlags(Object tag) {
        for (int i = 0; i < mSpans.size(); i++) {
            if (mSpans.get(i) == tag) return Spanned.SPAN_EXCLUSIVE_EXCLUSIVE;
        }
        return 0;
    }

    @Override
    @SuppressWarnings("unchecked")
    public <T> T[] getSpans(int start, int end, Class<T> type) {
        java.util.ArrayList<T> hits = new java.util.ArrayList<>();
        for (int i = 0; i < mSpans.size(); i++) {
            Object span = mSpans.get(i);
            int[] range = mSpanRange.get(i);
            if (range[1] <= start) continue;
            if (range[0] >= end && !(range[0] == start && range[1] == end)) continue;
            if (type == null || type.isInstance(span)) hits.add((T) span);
        }
        T[] result = (T[]) java.lang.reflect.Array.newInstance(
                type == null ? Object.class : type, hits.size());
        for (int i = 0; i < hits.size(); i++) result[i] = hits.get(i);
        return result;
    }

    @Override
    public int nextSpanTransition(int start, int limit, Class type) {
        int next = limit;
        for (int i = 0; i < mSpans.size(); i++) {
            Object span = mSpans.get(i);
            if (type != null && !type.isInstance(span)) continue;
            int[] range = mSpanRange.get(i);
            if (range[0] > start && range[0] < next) next = range[0];
            if (range[1] > start && range[1] < next) next = range[1];
        }
        return next;
    }

    @Override
    public String toString() {
        return mText.toString();
    }
}
