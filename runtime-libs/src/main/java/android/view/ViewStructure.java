package android.view;

import android.credentials.GetCredentialRequest;
import android.graphics.Matrix;
import android.graphics.Rect;
import android.os.Bundle;
import android.os.LocaleList;
import android.os.OutcomeReceiver;
import android.util.Pair;
import android.view.autofill.AutofillId;
import android.view.autofill.AutofillValue;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/** Mutable view snapshot supplied to accessibility and autofill services. */
public class ViewStructure {
    public static final String EXTRA_VIRTUAL_STRUCTURE_TYPE =
            "android.view.ViewStructure.extra.VIRTUAL_STRUCTURE_TYPE";
    public static final String EXTRA_VIRTUAL_STRUCTURE_VERSION_NUMBER =
            "android.view.ViewStructure.extra.VIRTUAL_STRUCTURE_VERSION_NUMBER";

    private final ArrayList<ViewStructure> children = new ArrayList<ViewStructure>();
    private final Rect tempRect = new Rect();
    private Bundle extras;
    private CharSequence hint;
    private CharSequence text;
    private int selectionStart;
    private int selectionEnd;
    private AutofillId autofillId;
    private int virtualId;
    private int inputType;
    private int autofillType;
    private int importantForAutofill;
    private int minTextEms;
    private int maxTextEms;
    private int maxTextLength;
    private String[] autofillHints;
    private CharSequence[] autofillOptions;
    private AutofillValue autofillValue;
    private LocaleList localeList;
    private HtmlInfo htmlInfo;
    private String[] receiveContentMimeTypes;
    private int id;
    private String packageName;
    private String typeName;
    private String entryName;
    private String className;
    private CharSequence contentDescription;
    private float elevation;
    private float alpha = 1f;
    private int visibility;
    private boolean enabled = true;
    private boolean clickable;
    private boolean longClickable;
    private boolean contextClickable;
    private boolean focusable;
    private boolean focused;
    private boolean accessibilityFocused;
    private boolean checkable;
    private boolean checked;
    private boolean selected;
    private boolean activated;
    private boolean opaque;
    private boolean dataSensitive;
    private float textSize;
    private int textForeground;
    private int textBackground;
    private int textStyle;
    private int[] textCharOffsets;
    private int[] textBaselines;
    private String hintIdEntry;
    private String textIdEntry;
    private String webDomain;
    private final Matrix transformation = new Matrix();
    private GetCredentialRequest credentialRequest;
    private OutcomeReceiver<android.credentials.GetCredentialResponse,
            android.credentials.GetCredentialException> credentialCallback;

    public ViewStructure() { }

    public void setId(int id, String packageName, String typeName, String entryName) {
        this.id = id;
        this.packageName = packageName;
        this.typeName = typeName;
        this.entryName = entryName;
    }
    public void setDimens(int left, int top, int scrollX, int scrollY,
                          int width, int height) {
        tempRect.set(left, top, left + width, top + height);
    }
    public void setTransformation(Matrix matrix) {
        if (matrix == null) transformation.reset(); else transformation.set(matrix);
    }
    public void setElevation(float elevation) { this.elevation = elevation; }
    public void setAlpha(float alpha) { this.alpha = alpha; }
    public void setVisibility(int visibility) { this.visibility = visibility; }
    public void setEnabled(boolean enabled) { this.enabled = enabled; }
    public void setClickable(boolean clickable) { this.clickable = clickable; }
    public void setLongClickable(boolean value) { longClickable = value; }
    public void setContextClickable(boolean value) { contextClickable = value; }
    public void setFocusable(boolean value) { focusable = value; }
    public void setFocused(boolean value) { focused = value; }
    public void setAccessibilityFocused(boolean value) { accessibilityFocused = value; }
    public void setCheckable(boolean value) { checkable = value; }
    public void setChecked(boolean value) { checked = value; }
    public void setSelected(boolean value) { selected = value; }
    public void setActivated(boolean value) { activated = value; }
    public void setOpaque(boolean value) { opaque = value; }
    public void setClassName(String value) { className = value; }
    public void setContentDescription(CharSequence value) { contentDescription = value; }
    public void setText(CharSequence value) { setText(value, -1, -1); }
    public void setText(CharSequence value, int start, int end) {
        text = value;
        selectionStart = start;
        selectionEnd = end;
    }
    public void setTextStyle(float size, int foreground, int background, int style) {
        textSize = size;
        textForeground = foreground;
        textBackground = background;
        textStyle = style;
    }
    public void setTextLines(int[] charOffsets, int[] baselines) {
        textCharOffsets = charOffsets == null ? null : charOffsets.clone();
        textBaselines = baselines == null ? null : baselines.clone();
    }
    public void setHint(CharSequence value) { hint = value; }
    public void setHintIdEntry(String entryName) { hintIdEntry = entryName; }
    public void setTextIdEntry(String entryName) { textIdEntry = entryName; }
    public CharSequence getText() { return text; }
    public int getTextSelectionStart() { return selectionStart; }
    public int getTextSelectionEnd() { return selectionEnd; }
    public CharSequence getHint() { return hint; }
    public Bundle getExtras() { return extras; }
    public boolean hasExtras() { return extras != null && !extras.isEmpty(); }
    public void setChildCount(int count) {
        children.clear();
        for (int i = 0; i < Math.max(0, count); i++) children.add(new ViewStructure());
    }
    public int addChildCount(int count) {
        int start = children.size();
        for (int i = 0; i < Math.max(0, count); i++) children.add(new ViewStructure());
        return start;
    }
    public int getChildCount() { return children.size(); }
    public ViewStructure newChild(int index) {
        if (index < 0 || index >= children.size()) return null;
        ViewStructure child = new ViewStructure();
        children.set(index, child);
        return child;
    }
    public ViewStructure asyncNewChild(int index) { return newChild(index); }
    public AutofillId getAutofillId() { return autofillId; }
    public void setAutofillId(AutofillId id) { autofillId = id; }
    public void setAutofillId(AutofillId parentId, int id) {
        autofillId = parentId == null ? null
                : new AutofillId(parentId.getViewId(), id, parentId.getSessionId());
        virtualId = id;
    }
    public void setAutofillType(int type) { autofillType = type; }
    public void setAutofillHints(String[] hints) {
        autofillHints = hints == null ? null : hints.clone();
    }
    public void setAutofillValue(AutofillValue value) { autofillValue = value; }
    public void setAutofillOptions(CharSequence[] options) {
        autofillOptions = options == null ? null : options.clone();
    }
    public void setInputType(int type) { inputType = type; }
    public void setImportantForAutofill(int mode) { importantForAutofill = mode; }
    public void setMinTextEms(int ems) { minTextEms = Math.max(0, ems); }
    public void setMaxTextEms(int ems) { maxTextEms = Math.max(0, ems); }
    public void setMaxTextLength(int length) { maxTextLength = Math.max(0, length); }
    public void setDataIsSensitive(boolean sensitive) { dataSensitive = sensitive; }
    public void setReceiveContentMimeTypes(String[] mimeTypes) {
        receiveContentMimeTypes = mimeTypes == null ? null : mimeTypes.clone();
    }
    public void asyncCommit() { }
    public Rect getTempRect() { return tempRect; }
    public void setWebDomain(String domain) { webDomain = domain; }
    public void setLocaleList(LocaleList locales) { localeList = locales; }
    public HtmlInfo.Builder newHtmlInfoBuilder(String tagName) {
        return new SimpleHtmlInfo.Builder(tagName);
    }
    public void setHtmlInfo(HtmlInfo info) { htmlInfo = info; }
    public GetCredentialRequest getPendingCredentialRequest() { return credentialRequest; }
    public OutcomeReceiver<android.credentials.GetCredentialResponse,
            android.credentials.GetCredentialException> getPendingCredentialCallback() {
        return credentialCallback;
    }
    public void setPendingCredentialRequest(GetCredentialRequest request,
            OutcomeReceiver<android.credentials.GetCredentialResponse,
                    android.credentials.GetCredentialException> callback) {
        credentialRequest = request;
        credentialCallback = callback;
    }
    public void clearCredentialManagerRequest() {
        credentialRequest = null;
        credentialCallback = null;
    }

    public abstract static class HtmlInfo {
        public abstract String getTag();
        public abstract List<Pair<String, String>> getAttributes();

        public abstract static class Builder {
            public abstract Builder addAttribute(String name, String value);
            public abstract HtmlInfo build();
        }
    }

    private static final class SimpleHtmlInfo extends HtmlInfo {
        private final String tag;
        private final ArrayList<Pair<String, String>> attributes;
        private SimpleHtmlInfo(String tag, ArrayList<Pair<String, String>> attributes) {
            this.tag = tag;
            this.attributes = attributes;
        }
        @Override public String getTag() { return tag; }
        @Override public List<Pair<String, String>> getAttributes() {
            return Collections.unmodifiableList(attributes);
        }
        public static final class Builder extends HtmlInfo.Builder {
            private final String tag;
            private final ArrayList<Pair<String, String>> attributes =
                    new ArrayList<Pair<String, String>>();
            Builder(String tag) { this.tag = tag; }
            @Override public HtmlInfo.Builder addAttribute(String name, String value) {
                attributes.add(new Pair<String, String>(name, value));
                return this;
            }
            @Override public HtmlInfo build() {
                return new SimpleHtmlInfo(tag, attributes);
            }
        }
    }
}
