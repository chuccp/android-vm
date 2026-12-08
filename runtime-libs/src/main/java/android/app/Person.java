package android.app;

import android.graphics.drawable.Icon;
import android.net.Uri;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.Set;

/** Immutable identity attached to notifications and messaging styles. */
public final class Person implements Parcelable {
    private final CharSequence mName;
    private final Icon mIcon;
    private final String mUri;
    private final String mKey;
    private final boolean mImportant;
    private final boolean mBot;
    private final Bundle mExtras;
    private final Set<String> mKeys;

    private Person(Builder builder) {
        mName = builder.mName;
        mIcon = builder.mIcon;
        mUri = builder.mUri;
        mKey = builder.mKey;
        mImportant = builder.mImportant;
        mBot = builder.mBot;
        mExtras = builder.mExtras;
        mKeys = Collections.unmodifiableSet(new LinkedHashSet<>(builder.mKeys));
    }

    public CharSequence getName() {
        return mName;
    }

    public Icon getIcon() {
        return mIcon;
    }

    public String getUri() {
        return mUri;
    }

    public String getKey() {
        return mKey;
    }

    public boolean isImportant() {
        return mImportant;
    }

    public boolean isBot() {
        return mBot;
    }

    public Set<String> resolveToLegacyUris() {
        return mKeys;
    }

    public Bundle getExtras() {
        return mExtras;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeString(mName == null ? null : mName.toString());
        dest.writeValue(mIcon);
        dest.writeString(mUri);
        dest.writeString(mKey);
        dest.writeInt(mImportant ? 1 : 0);
        dest.writeInt(mBot ? 1 : 0);
        dest.writeBundle(mExtras);
    }

    public static final class Builder {
        private CharSequence mName;
        private Icon mIcon;
        private String mUri;
        private String mKey;
        private boolean mImportant;
        private boolean mBot;
        private Bundle mExtras;
        private final Set<String> mKeys = new LinkedHashSet<>();

        public Builder() {}

        public Builder(Person person) {
            if (person == null) return;
            mName = person.mName;
            mIcon = person.mIcon;
            mUri = person.mUri;
            mKey = person.mKey;
            mImportant = person.mImportant;
            mBot = person.mBot;
            mExtras = person.mExtras;
            mKeys.addAll(person.mKeys);
        }

        public Builder setName(CharSequence name) {
            mName = name;
            return this;
        }

        public Builder setIcon(Icon icon) {
            mIcon = icon;
            return this;
        }

        public Builder setUri(String uri) {
            mUri = uri;
            return this;
        }

        public Builder setKey(String key) {
            mKey = key;
            return this;
        }

        public Builder setImportant(boolean important) {
            mImportant = important;
            return this;
        }

        public Builder setBot(boolean bot) {
            mBot = bot;
            return this;
        }

        public Builder addToFamily(String uri) {
            if (uri != null) mKeys.add(uri);
            return this;
        }

        public Builder setExtras(Bundle extras) {
            mExtras = extras;
            return this;
        }

        public Person build() {
            return new Person(this);
        }
    }
}
