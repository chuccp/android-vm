package android.view;

/**
 * Guest 侧 android.view.ViewStructure（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ViewStructure {

    public ViewStructure() {
    }

    public void setId(int a0, java.lang.String a1, java.lang.String a2, java.lang.String a3) {
    }

    public void setDimens(int a0, int a1, int a2, int a3, int a4, int a5) {
    }

    public void setTransformation(android.graphics.Matrix a0) {
    }

    public void setElevation(float a0) {
    }

    public void setAlpha(float a0) {
    }

    public void setVisibility(int a0) {
    }

    public void setEnabled(boolean a0) {
    }

    public void setClickable(boolean a0) {
    }

    public void setLongClickable(boolean a0) {
    }

    public void setContextClickable(boolean a0) {
    }

    public void setFocusable(boolean a0) {
    }

    public void setFocused(boolean a0) {
    }

    public void setAccessibilityFocused(boolean a0) {
    }

    public void setCheckable(boolean a0) {
    }

    public void setChecked(boolean a0) {
    }

    public void setSelected(boolean a0) {
    }

    public void setActivated(boolean a0) {
    }

    public void setOpaque(boolean a0) {
    }

    public void setClassName(java.lang.String a0) {
    }

    public void setContentDescription(java.lang.CharSequence a0) {
    }

    public void setText(java.lang.CharSequence a0) {
    }

    public void setText(java.lang.CharSequence a0, int a1, int a2) {
    }

    public void setTextStyle(float a0, int a1, int a2, int a3) {
    }

    public void setTextLines(int[] a0, int[] a1) {
    }

    public void setTextIdEntry(java.lang.String a0) {
    }

    public void setHint(java.lang.CharSequence a0) {
    }

    public void setHintIdEntry(java.lang.String a0) {
    }

    public java.lang.CharSequence getText() {
        return null;
    }

    public int getTextSelectionStart() {
        return 0;
    }

    public int getTextSelectionEnd() {
        return 0;
    }

    public java.lang.CharSequence getHint() {
        return null;
    }

    public android.os.Bundle getExtras() {
        return null;
    }

    public boolean hasExtras() {
        return false;
    }

    public void setChildCount(int a0) {
    }

    public int addChildCount(int a0) {
        return 0;
    }

    public int getChildCount() {
        return 0;
    }

    public android.view.ViewStructure newChild(int a0) {
        return null;
    }

    public android.view.ViewStructure asyncNewChild(int a0) {
        return null;
    }

    public android.credentials.GetCredentialRequest getPendingCredentialRequest() {
        return null;
    }

    public android.os.OutcomeReceiver getPendingCredentialCallback() {
        return null;
    }

    public android.view.autofill.AutofillId getAutofillId() {
        return null;
    }

    public void setAutofillId(android.view.autofill.AutofillId a0) {
    }

    public void setAutofillId(android.view.autofill.AutofillId a0, int a1) {
    }

    public void setAutofillType(int a0) {
    }

    public void setAutofillHints(java.lang.String[] a0) {
    }

    public void setAutofillValue(android.view.autofill.AutofillValue a0) {
    }

    public void setAutofillOptions(java.lang.CharSequence[] a0) {
    }

    public void setImportantForAutofill(int a0) {
    }

    public void setReceiveContentMimeTypes(java.lang.String[] a0) {
    }

    public void setInputType(int a0) {
    }

    public void setDataIsSensitive(boolean a0) {
    }

    public void setMinTextEms(int a0) {
    }

    public void setMaxTextEms(int a0) {
    }

    public void setMaxTextLength(int a0) {
    }

    public void asyncCommit() {
    }

    public void setWebDomain(java.lang.String a0) {
    }

    public void setLocaleList(android.os.LocaleList a0) {
    }

    public android.view.ViewStructure.HtmlInfo.Builder newHtmlInfoBuilder(java.lang.String a0) {
        return null;
    }

    public void setHtmlInfo(android.view.ViewStructure.HtmlInfo a0) {
    }

    public void setPendingCredentialRequest(android.credentials.GetCredentialRequest a0, android.os.OutcomeReceiver a1) {
    }

    public void clearCredentialManagerRequest() {
    }

    public class HtmlInfo {

        public HtmlInfo() {
        }

        public java.lang.String getTag() {
            return null;
        }

        public java.util.List getAttributes() {
            return null;
        }

        public class Builder {

            public Builder() {
            }

            public android.view.ViewStructure.HtmlInfo.Builder addAttribute(java.lang.String a0, java.lang.String a1) {
                return null;
            }

            public android.view.ViewStructure.HtmlInfo build() {
                return null;
            }
        }
    }
}
