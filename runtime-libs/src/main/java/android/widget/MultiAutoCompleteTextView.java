package android.widget;

import android.content.Context;
import android.text.Editable;
import android.util.AttributeSet;

/** Auto-complete text view that completes individual delimited tokens. */
public class MultiAutoCompleteTextView extends AutoCompleteTextView {
    public interface Tokenizer {
        int findTokenStart(CharSequence text, int cursor);

        int findTokenEnd(CharSequence text, int cursor);

        CharSequence terminateToken(CharSequence text);
    }

    private Tokenizer tokenizer = new CommaTokenizer();

    public MultiAutoCompleteTextView(Context context) {
        super(context);
    }

    public MultiAutoCompleteTextView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public MultiAutoCompleteTextView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public MultiAutoCompleteTextView(Context context, AttributeSet attrs, int defStyleAttr,
                                     int defStyleRes) {
        super(context, attrs, defStyleAttr);
    }

    public void setTokenizer(Tokenizer tokenizer) {
        if (tokenizer == null) throw new NullPointerException("tokenizer");
        this.tokenizer = tokenizer;
    }

    public Tokenizer getTokenizer() {
        return tokenizer;
    }

    @Override
    public boolean enoughToFilter() {
        Editable editable = getText();
        int cursor = getSelectionEnd();
        return cursor >= 0 && cursor - tokenizer.findTokenStart(editable, cursor)
                >= getThreshold();
    }

    @Override
    public void performCompletion() {
        int cursor = getSelectionEnd();
        if (cursor < 0) return;
        CharSequence text = getText();
        int start = tokenizer.findTokenStart(text, cursor);
        int end = tokenizer.findTokenEnd(text, cursor);
        replaceText(tokenizer.terminateToken(text.subSequence(start, end)));
    }

    protected void replaceText(CharSequence text) {
        int cursor = getSelectionEnd();
        if (cursor < 0) return;
        Editable editable = getText();
        int start = tokenizer.findTokenStart(editable, cursor);
        int end = tokenizer.findTokenEnd(editable, cursor);
        editable.replace(start, end, text);
    }

    protected void performFiltering(CharSequence text, int keyCode) {
        // The host widget owns the dropdown; filtering is a no-op in the guest shell.
    }

    /**
     * Compatibility overload retained by the public SDK for custom subclasses.
     */
    protected void performFiltering(CharSequence text, int start, int end, int keyCode) {
        performFiltering(text.subSequence(start, end), keyCode);
    }

    public void performValidation() {
    }

    public static class CommaTokenizer implements Tokenizer {
        public int findTokenStart(CharSequence text, int cursor) {
            int i = cursor;
            while (i > 0 && text.charAt(i - 1) != ',') i--;
            while (i < cursor && text.charAt(i) == ' ') i++;
            return i;
        }

        public int findTokenEnd(CharSequence text, int cursor) {
            int i = cursor;
            int length = text.length();
            while (i < length) {
                if (text.charAt(i) == ',') return i;
                i++;
            }
            return length;
        }

        public CharSequence terminateToken(CharSequence text) {
            int i = text.length();
            while (i > 0 && text.charAt(i - 1) == ' ') i--;
            if (i > 0 && text.charAt(i - 1) == ',') return text;
            return text + ", ";
        }
    }
}
