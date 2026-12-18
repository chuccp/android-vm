package android.app;

import android.content.Intent;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

/** Input for an Android remote action (notification reply / wearable actions). */
public final class RemoteInput implements Parcelable {
    public static final int SOURCE_FREE_FORM_INPUT = 0;
    public static final int SOURCE_CHOICE = 1;
    public static final String EXTRA_RESULTS_SOURCE =
            "android.remoteinput.resultsSource";

    private static final String EXTRA_RESULTS = "android.remoteinput.results";
    private static final String EXTRA_RESULTS_DATA = "android.remoteinput.resultsData";

    private final String mResultKey;
    private final CharSequence mLabel;
    private final CharSequence[] mChoices;
    private final boolean mAllowFreeFormInput;
    private final Bundle mExtras;

    private RemoteInput(String resultKey, CharSequence label,
                        CharSequence[] choices, boolean allowFreeFormInput,
                        Bundle extras) {
        mResultKey = resultKey;
        mLabel = label;
        mChoices = choices;
        mAllowFreeFormInput = allowFreeFormInput;
        mExtras = extras;
    }

    public String getResultKey() {
        return mResultKey;
    }

    public CharSequence getLabel() {
        return mLabel;
    }

    public CharSequence[] getChoices() {
        return mChoices == null ? null : mChoices.clone();
    }

    public boolean getAllowFreeFormInput() {
        return mAllowFreeFormInput;
    }

    public Bundle getExtras() {
        return mExtras;
    }

    public static void addResultsToIntent(RemoteInput[] remoteInputs, Intent intent,
                                          Bundle results) {
        if (remoteInputs == null || intent == null || results == null) return;
        Bundle data = new Bundle();
        for (RemoteInput input : remoteInputs) {
            if (input == null || input.mResultKey == null) continue;
            if (results.containsKey(input.mResultKey)) {
                CharSequence value = results.getCharSequence(input.mResultKey);
                if (value != null) data.putCharSequence(input.mResultKey, value);
            }
        }
        intent.putExtra(EXTRA_RESULTS_DATA, data);
        Bundle resultsBundle = new Bundle();
        resultsBundle.putBundle(EXTRA_RESULTS_DATA, data);
        intent.putExtra(EXTRA_RESULTS, resultsBundle);
    }

    public static Bundle getResultsFromIntent(Intent intent) {
        if (intent == null) return null;
        Bundle resultsBundle = intent.getBundleExtra(EXTRA_RESULTS);
        if (resultsBundle != null) {
            Bundle data = resultsBundle.getBundle(EXTRA_RESULTS_DATA);
            if (data != null) return data;
            return resultsBundle;
        }
        return intent.getBundleExtra(EXTRA_RESULTS_DATA);
    }

    public static void setResultsSource(Intent intent, int source) {
        if (intent == null) return;
        Bundle resultsBundle = intent.getBundleExtra(EXTRA_RESULTS);
        if (resultsBundle == null) resultsBundle = new Bundle();
        resultsBundle.putInt(EXTRA_RESULTS_SOURCE, source);
        intent.putExtra(EXTRA_RESULTS, resultsBundle);
    }

    public static int getResultsSource(Intent intent) {
        if (intent == null) return SOURCE_FREE_FORM_INPUT;
        Bundle resultsBundle = intent.getBundleExtra(EXTRA_RESULTS);
        if (resultsBundle == null) return SOURCE_FREE_FORM_INPUT;
        return resultsBundle.getInt(EXTRA_RESULTS_SOURCE, SOURCE_FREE_FORM_INPUT);
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeString(mResultKey);
        dest.writeValue(mLabel);
        dest.writeValue(mChoices);
        dest.writeInt(mAllowFreeFormInput ? 1 : 0);
        dest.writeBundle(mExtras);
    }

    public static final Parcelable.Creator<RemoteInput> CREATOR =
            new Parcelable.Creator<RemoteInput>() {
                @Override
                public RemoteInput createFromParcel(Parcel source) {
                    ClassLoader loader = RemoteInput.class.getClassLoader();
                    String resultKey = source.readString();
                    CharSequence label = (CharSequence) source.readValue(loader);
                    CharSequence[] choices = (CharSequence[]) source.readValue(loader);
                    boolean allowFreeFormInput = source.readInt() != 0;
                    Bundle extras = source.readBundle(loader);
                    return new RemoteInput(resultKey, label, choices,
                            allowFreeFormInput, extras);
                }

                @Override
                public RemoteInput[] newArray(int size) {
                    return new RemoteInput[size];
                }
            };

    /** Builder for remote-input metadata. */
    public static final class Builder {
        private final String mResultKey;
        private CharSequence mLabel;
        private CharSequence[] mChoices;
        private boolean mAllowFreeFormInput = true;
        private Bundle mExtras;

        public Builder(String resultKey) {
            if (resultKey == null) {
                throw new IllegalArgumentException("Result key can't be null");
            }
            mResultKey = resultKey;
        }

        public Builder(RemoteInput source) {
            mResultKey = source != null ? source.mResultKey : "";
            if (source != null) {
                mLabel = source.mLabel;
                mChoices = source.mChoices;
                mAllowFreeFormInput = source.mAllowFreeFormInput;
                mExtras = source.mExtras;
            }
        }

        public Builder setLabel(CharSequence label) {
            mLabel = label;
            return this;
        }

        public Builder setChoices(CharSequence[] choices) {
            mChoices = choices == null ? null : choices.clone();
            return this;
        }

        public Builder setAllowFreeFormInput(boolean allow) {
            mAllowFreeFormInput = allow;
            return this;
        }

        public Builder setAllowDataType(String mimeType, boolean doAllow) {
            if (mExtras == null) mExtras = new Bundle();
            mExtras.putBoolean("android.remoteinput.mimetype." + mimeType, doAllow);
            return this;
        }

        public Builder addExtras(Bundle extras) {
            if (extras != null) {
                if (mExtras == null) mExtras = new Bundle();
                mExtras.putAll(extras);
            }
            return this;
        }

        public RemoteInput build() {
            return new RemoteInput(mResultKey, mLabel, mChoices,
                    mAllowFreeFormInput, mExtras);
        }
    }
}