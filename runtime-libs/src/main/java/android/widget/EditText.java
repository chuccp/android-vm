package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.text.Editable;
import android.text.SpannableStringBuilder;

/** Editable text field using TextView rendering semantics. */
public class EditText extends TextView {
    public EditText(Context context) {
        super(context);
        setFocusable(true);
        setTextSize(16.0f);
        setPadding(8, 8, 8, 8);
        setMinimumHeight(Math.round(48.0f
                * getResources().getDisplayMetrics().density));
    }

    public EditText(Context context, AttributeSet attrs) {
        this(context);
    }

    public EditText(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    @Override
    public Editable getText() {
        CharSequence text = super.getText();
        if (text == null || text instanceof Editable) return (Editable) text;
        return new SpannableStringBuilder(text);
    }
}
