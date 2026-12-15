package android.text;

/**
 * Guest 侧 android.text.SpannableStringBuilder（lib owner）。
 *
 * <p>最小可变文本实现：StringBuilder 承载字符，供 TextWatcher 回调与
 * setText(CharSequence) 的 Editable 面使用（不做 span 模型）。
 */
public class SpannableStringBuilder implements Editable {

    private final StringBuilder mText;

    public SpannableStringBuilder() {
        mText = new StringBuilder();
    }

    public SpannableStringBuilder(CharSequence text) {
        mText = new StringBuilder(text == null ? "" : text.toString());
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
        return mText.subSequence(start, end);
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
    public String toString() {
        return mText.toString();
    }
}
