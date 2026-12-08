package android.app;

import android.content.Intent;
import android.os.Bundle;

import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.Set;

/** Text input contract attached to notification actions. */
public final class RemoteInput {
    public static final int SOURCE_FREE_FORM_INPUT = 0;
    public static final int SOURCE_CHOICE = 1;
    public static final int EDIT_CHOICES_BEFORE_SENDING_AUTO = 0;
    public static final int EDIT_CHOICES_BEFORE_SENDING_NEVER = 1;
    public static final int EDIT_CHOICES_BEFORE_SENDING_ALWAYS = 2;

    private static final String RESULTS_DATA =
            "android.remoteinput.resultsData";
    private static final String RESULTS_SOURCE =
            "android.remoteinput.resultsSource";

    private final String mResultKey;
    private final CharSequence mLabel;
    private final CharSequence[] mChoices;
    private final boolean mAllowFreeFormInput;
    private final int mEditChoicesBeforeSending;
    private final Bundle mExtras;
    private final Set<String> mAllowedDataTypes;

    private RemoteInput(Builder builder) {
        mResultKey = builder.mResultKey;
        mLabel = builder.mLabel;
        mChoices = builder.mChoices == null
                ? new CharSequence[0] : builder.mChoices.clone();
        mAllowFreeFormInput = builder.mAllowFreeFormInput;
        mEditChoicesBeforeSending = builder.mEditChoicesBeforeSending;
        mExtras = builder.mExtras;
        mAllowedDataTypes = Collections.unmodifiableSet(
                new LinkedHashSet<>(builder.mAllowedDataTypes));
    }

    public String getResultKey() {
        return mResultKey;
    }

    public CharSequence getLabel() {
        return mLabel;
    }

    public CharSequence[] getChoices() {
        return mChoices.clone();
    }

    public Set<String> getAllowedDataTypes() {
        return mAllowedDataTypes;
    }

    public boolean isDataOnly() {
        return !getAllowFreeFormInput() &&
                (getChoices() == null || getChoices().length == 0) &&
                !getAllowedDataTypes().isEmpty();
    }

    public boolean getAllowFreeFormInput() {
        return mAllowFreeFormInput;
    }

    public int getEditChoicesBeforeSending() {
        return mEditChoicesBeforeSending;
    }

    public Bundle getExtras() {
        return mExtras;
    }

    public static void addResultsToIntent(RemoteInput[] remoteInputs,
                                          Intent intent, Bundle results) {
        if (remoteInputs == null || intent == null || results == null) return;
        Bundle merged = intent.getBundleExtra(RESULTS_DATA);
        if (merged == null) merged = new Bundle();
        for (RemoteInput input : remoteInputs) {
            if (input == null || input.mResultKey == null) continue;
            CharSequence value = results.getCharSequence(input.mResultKey);
            if (value != null) merged.putCharSequence(input.mResultKey, value);
        }
        intent.putExtra(RESULTS_DATA, merged);
    }

    public static Bundle getResultsFromIntent(Intent intent) {
        return intent == null ? null : intent.getBundleExtra(RESULTS_DATA);
    }

    public static void setResultsSource(Intent intent, int source) {
        if (intent != null) intent.putExtra(RESULTS_SOURCE, source);
    }

    public static int getResultsSource(Intent intent) {
        return intent == null ? SOURCE_FREE_FORM_INPUT
                : intent.getIntExtra(RESULTS_SOURCE, SOURCE_FREE_FORM_INPUT);
    }

    public static final class Builder {
        private final String mResultKey;
        private CharSequence mLabel;
        private CharSequence[] mChoices;
        private boolean mAllowFreeFormInput = true;
        private int mEditChoicesBeforeSending =
                EDIT_CHOICES_BEFORE_SENDING_AUTO;
        private Bundle mExtras;
        private final Set<String> mAllowedDataTypes = new LinkedHashSet<>();

        public Builder(String resultKey) {
            if (resultKey == null) {
                throw new IllegalArgumentException("resultKey is null");
            }
            mResultKey = resultKey;
        }

        public Builder setLabel(CharSequence label) {
            mLabel = label;
            return this;
        }

        public Builder setChoices(CharSequence[] choices) {
            mChoices = choices == null ? null : choices.clone();
            return this;
        }

        public Builder setAllowDataType(String mimeType, boolean allow) {
            if (mimeType == null) {
                throw new IllegalArgumentException("mimeType is null");
            }
            if (allow) mAllowedDataTypes.add(mimeType);
            else mAllowedDataTypes.remove(mimeType);
            return this;
        }

        public Builder setAllowFreeFormInput(boolean allowFreeFormInput) {
            mAllowFreeFormInput = allowFreeFormInput;
            return this;
        }

        public Builder setEditChoicesBeforeSending(
                int editChoicesBeforeSending) {
            mEditChoicesBeforeSending = editChoicesBeforeSending;
            return this;
        }

        public Builder addExtras(Bundle extras) {
            if (extras != null) {
                if (mExtras == null) mExtras = new Bundle();
                mExtras.putAll(extras);
            }
            return this;
        }

        public Builder setExtras(Bundle extras) {
            mExtras = extras;
            return this;
        }

        public Bundle getExtras() {
            if (mExtras == null) mExtras = new Bundle();
            return mExtras;
        }

        public RemoteInput build() {
            return new RemoteInput(this);
        }
    }
}
