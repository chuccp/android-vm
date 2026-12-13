package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.MultiAutoCompleteTextView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link AutoCompleteTextView} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class MultiAutoCompleteTextView extends AutoCompleteTextView {

    public MultiAutoCompleteTextView(Context context) {
        super(context);
    }

    public MultiAutoCompleteTextView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public MultiAutoCompleteTextView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public MultiAutoCompleteTextView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    /** AOSP 同形：多值输入的分词器接口。 */
    public interface Tokenizer {
        int findTokenStart(CharSequence text, int cursor);

        int findTokenEnd(CharSequence text, int cursor);

        CharSequence terminateToken(CharSequence text);
    }

    /** AOSP 同形：逗号分词。 */
    public static class CommaTokenizer implements Tokenizer {
        @Override
        public int findTokenStart(CharSequence text, int cursor) {
            int i = cursor;
            while (i > 0 && text.charAt(i - 1) != ',') i--;
            while (i < cursor && text.charAt(i) == ' ') i++;
            return i;
        }

        @Override
        public int findTokenEnd(CharSequence text, int cursor) {
            int i = cursor;
            int len = text.length();
            while (i < len) {
                if (text.charAt(i) == ',') return i;
                i++;
            }
            return len;
        }

        @Override
        public CharSequence terminateToken(CharSequence text) {
            return text.toString() + ", ";
        }
    }

    private Tokenizer mTokenizer;

    public void setTokenizer(Tokenizer tokenizer) {
        mTokenizer = tokenizer;
    }

    public Tokenizer getTokenizer() {
        return mTokenizer;
    }
}
