package android.view.textclassifier;

/**
 * Guest 侧 android.view.textclassifier.TextLinks（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class TextLinks implements android.os.Parcelable {

    public static final int APPLY_STRATEGY_IGNORE = 0;
    public static final int APPLY_STRATEGY_REPLACE = 1;
    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int STATUS_DIFFERENT_TEXT = 3;
    public static final int STATUS_LINKS_APPLIED = 0;
    public static final int STATUS_NO_LINKS_APPLIED = 2;
    public static final int STATUS_NO_LINKS_FOUND = 1;
    public static final int STATUS_UNSUPPORTED_CHARACTER = 4;

    public TextLinks() {
    }

    public java.lang.CharSequence getText() {
        return null;
    }

    public java.util.Collection getLinks() {
        return null;
    }

    public android.os.Bundle getExtras() {
        return null;
    }

    public int apply(android.text.Spannable a0, int a1, java.util.function.Function a2) {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public final class Builder {

        public Builder() {
        }

        public Builder(java.lang.String a0) {
        }

        public android.view.textclassifier.TextLinks.Builder addLink(int a0, int a1, java.util.Map a2) {
            return null;
        }

        public android.view.textclassifier.TextLinks.Builder addLink(int a0, int a1, java.util.Map a2, android.os.Bundle a3) {
            return null;
        }

        public android.view.textclassifier.TextLinks.Builder clearTextLinks() {
            return null;
        }

        public android.view.textclassifier.TextLinks.Builder setExtras(android.os.Bundle a0) {
            return null;
        }

        public android.view.textclassifier.TextLinks build() {
            return null;
        }
    }

    public final class Request implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public Request() {
        }

        public java.lang.CharSequence getText() {
            return null;
        }

        public android.os.LocaleList getDefaultLocales() {
            return null;
        }

        public android.view.textclassifier.TextClassifier.EntityConfig getEntityConfig() {
            return null;
        }

        public java.time.ZonedDateTime getReferenceTime() {
            return null;
        }

        public java.lang.String getCallingPackageName() {
            return null;
        }

        public android.os.Bundle getExtras() {
            return null;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public final class Builder {

            public Builder() {
            }

            public Builder(java.lang.CharSequence a0) {
            }

            public android.view.textclassifier.TextLinks.Request.Builder setDefaultLocales(android.os.LocaleList a0) {
                return null;
            }

            public android.view.textclassifier.TextLinks.Request.Builder setEntityConfig(android.view.textclassifier.TextClassifier.EntityConfig a0) {
                return null;
            }

            public android.view.textclassifier.TextLinks.Request.Builder setExtras(android.os.Bundle a0) {
                return null;
            }

            public android.view.textclassifier.TextLinks.Request.Builder setReferenceTime(java.time.ZonedDateTime a0) {
                return null;
            }

            public android.view.textclassifier.TextLinks.Request build() {
                return null;
            }
        }
    }

    public final class TextLink implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public TextLink() {
        }

        public int getStart() {
            return 0;
        }

        public int getEnd() {
            return 0;
        }

        public int getEntityCount() {
            return 0;
        }

        public java.lang.String getEntity(int a0) {
            return null;
        }

        public float getConfidenceScore(java.lang.String a0) {
            return 0.0f;
        }

        public android.os.Bundle getExtras() {
            return null;
        }

        public java.lang.String toString() {
            return null;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }
    }

    public class TextLinkSpan extends android.text.style.ClickableSpan {

        public TextLinkSpan() {
        }

        public TextLinkSpan(android.view.textclassifier.TextLinks.TextLink a0) {
        }

        public void onClick(android.view.View a0) {
        }

        public android.view.textclassifier.TextLinks.TextLink getTextLink() {
            return null;
        }
    }
}
