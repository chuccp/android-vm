package android.widget;

public interface AutoCompleteTextView$Validator {
    boolean isValid(CharSequence text);
    CharSequence fixText(CharSequence invalidText);
}
