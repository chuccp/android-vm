package android.view.textclassifier;

/**
 * Guest text-classification seam. AndroidX and widgets only require the
 * configured classifier object; classification work is provided by the host
 * when an application uses that subsystem.
 */
public interface TextClassifier {
    String EXTRA_FROM_TEXT_CLASSIFIER = "android.view.textclassifier.extra.FROM_TEXT_CLASSIFIER";
    String HINT_TEXT_IS_EDITABLE = "android.text_is_editable";
    String HINT_TEXT_IS_NOT_EDITABLE = "android.text_is_not_editable";
    String TYPE_ADDRESS = "address";
    String TYPE_DATE = "date";
    String TYPE_DATE_TIME = "date_time";
    String TYPE_EMAIL = "email";
    String TYPE_FLIGHT_NUMBER = "flight_number";
    String TYPE_OTHER = "other";
    String TYPE_PHONE = "phone";
    String TYPE_UNKNOWN = "unknown";
    String TYPE_URL = "url";
    String WIDGET_TYPE_CLIPBOARD = "clipboard";
    String WIDGET_TYPE_CUSTOM_EDITTEXT = "custom_edittext";
    String WIDGET_TYPE_CUSTOM_TEXTVIEW = "custom_textview";
    String WIDGET_TYPE_CUSTOM_UNSELECTABLE_TEXTVIEW = "custom_unselectable_textview";
    String WIDGET_TYPE_EDITTEXT = "edittext";
    String WIDGET_TYPE_EDIT_WEBVIEW = "edit_webview";
    String WIDGET_TYPE_NOTIFICATION = "notification";
    String WIDGET_TYPE_TEXTVIEW = "textview";
    String WIDGET_TYPE_UNKNOWN = "unknown";
    String WIDGET_TYPE_UNSELECTABLE_TEXTVIEW = "unselectable_textview";
    String WIDGET_TYPE_WEBVIEW = "webview";

    TextClassifier NO_OP = new TextClassifier() {
    };
}
