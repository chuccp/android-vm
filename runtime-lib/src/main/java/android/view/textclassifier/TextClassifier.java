package android.view.textclassifier;

/**
 * Guest 侧 android.view.textclassifier.TextClassifier（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface TextClassifier {

    public static final java.lang.String EXTRA_FROM_TEXT_CLASSIFIER = "android.view.textclassifier.extra.FROM_TEXT_CLASSIFIER";
    public static final java.lang.String HINT_TEXT_IS_EDITABLE = "android.text_is_editable";
    public static final java.lang.String HINT_TEXT_IS_NOT_EDITABLE = "android.text_is_not_editable";
    public static final android.view.textclassifier.TextClassifier NO_OP = null;
    public static final java.lang.String TYPE_ADDRESS = "address";
    public static final java.lang.String TYPE_DATE = "date";
    public static final java.lang.String TYPE_DATE_TIME = "datetime";
    public static final java.lang.String TYPE_EMAIL = "email";
    public static final java.lang.String TYPE_FLIGHT_NUMBER = "flight";
    public static final java.lang.String TYPE_OTHER = "other";
    public static final java.lang.String TYPE_PHONE = "phone";
    public static final java.lang.String TYPE_UNKNOWN = "";
    public static final java.lang.String TYPE_URL = "url";
    public static final java.lang.String WIDGET_TYPE_CLIPBOARD = "clipboard";
    public static final java.lang.String WIDGET_TYPE_CUSTOM_EDITTEXT = "customedit";
    public static final java.lang.String WIDGET_TYPE_CUSTOM_TEXTVIEW = "customview";
    public static final java.lang.String WIDGET_TYPE_CUSTOM_UNSELECTABLE_TEXTVIEW = "nosel-customview";
    public static final java.lang.String WIDGET_TYPE_EDITTEXT = "edittext";
    public static final java.lang.String WIDGET_TYPE_EDIT_WEBVIEW = "edit-webview";
    public static final java.lang.String WIDGET_TYPE_NOTIFICATION = "notification";
    public static final java.lang.String WIDGET_TYPE_TEXTVIEW = "textview";
    public static final java.lang.String WIDGET_TYPE_UNKNOWN = "unknown";
    public static final java.lang.String WIDGET_TYPE_UNSELECTABLE_TEXTVIEW = "nosel-textview";
    public static final java.lang.String WIDGET_TYPE_WEBVIEW = "webview";

    default android.view.textclassifier.TextSelection suggestSelection(android.view.textclassifier.TextSelection.Request a0) {
        return null;
    }

    default android.view.textclassifier.TextSelection suggestSelection(java.lang.CharSequence a0, int a1, int a2, android.os.LocaleList a3) {
        return null;
    }

    default android.view.textclassifier.TextClassification classifyText(android.view.textclassifier.TextClassification.Request a0) {
        return null;
    }

    default android.view.textclassifier.TextClassification classifyText(java.lang.CharSequence a0, int a1, int a2, android.os.LocaleList a3) {
        return null;
    }

    default android.view.textclassifier.TextLinks generateLinks(android.view.textclassifier.TextLinks.Request a0) {
        return null;
    }

    default int getMaxGenerateLinksTextLength() {
        return 0;
    }

    default android.view.textclassifier.TextLanguage detectLanguage(android.view.textclassifier.TextLanguage.Request a0) {
        return null;
    }

    default android.view.textclassifier.ConversationActions suggestConversationActions(android.view.textclassifier.ConversationActions.Request a0) {
        return null;
    }

    default void onSelectionEvent(android.view.textclassifier.SelectionEvent a0) {
    }

    default void onTextClassifierEvent(android.view.textclassifier.TextClassifierEvent a0) {
    }

    default void destroy() {
    }

    default boolean isDestroyed() {
        return false;
    }

    public final class EntityConfig implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public EntityConfig() {
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public static android.view.textclassifier.TextClassifier.EntityConfig createWithHints(java.util.Collection a0) {
            return null;
        }

        public static android.view.textclassifier.TextClassifier.EntityConfig create(java.util.Collection a0, java.util.Collection a1, java.util.Collection a2) {
            return null;
        }

        public static android.view.textclassifier.TextClassifier.EntityConfig createWithExplicitEntityList(java.util.Collection a0) {
            return null;
        }

        public java.util.Collection resolveEntityListModifications(java.util.Collection a0) {
            return null;
        }

        public java.util.Collection getHints() {
            return null;
        }

        public boolean shouldIncludeTypesFromTextClassifier() {
            return false;
        }

        public int describeContents() {
            return 0;
        }

        public final class Builder {

            public Builder() {
            }

            public android.view.textclassifier.TextClassifier.EntityConfig.Builder setIncludedTypes(java.util.Collection a0) {
                return null;
            }

            public android.view.textclassifier.TextClassifier.EntityConfig.Builder setExcludedTypes(java.util.Collection a0) {
                return null;
            }

            public android.view.textclassifier.TextClassifier.EntityConfig.Builder includeTypesFromTextClassifier(boolean a0) {
                return null;
            }

            public android.view.textclassifier.TextClassifier.EntityConfig.Builder setHints(java.util.Collection a0) {
                return null;
            }

            public android.view.textclassifier.TextClassifier.EntityConfig build() {
                return null;
            }
        }
    }
}
