package android.app;

import android.os.Parcel;
import android.os.Parcelable;

/** Immutable description of a person referenced by notifications. */
public final class Person implements Parcelable {
    private final CharSequence mName;
    private final String mKey;
    private final boolean mImportant;
    private final String mUri;

    private Person(Builder builder) {
        mName = builder.mName;
        mKey = builder.mKey;
        mImportant = builder.mImportant;
        mUri = builder.mUri;
    }

    public CharSequence getName() {
        return mName;
    }

    public String getKey() {
        return mKey;
    }

    public boolean isImportant() {
        return mImportant;
    }

    public String getUri() {
        return mUri;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeValue(mName);
        dest.writeString(mKey);
        dest.writeInt(mImportant ? 1 : 0);
        dest.writeString(mUri);
    }

    public static final Parcelable.Creator<Person> CREATOR =
            new Parcelable.Creator<Person>() {
                @Override
                public Person createFromParcel(Parcel source) {
                    ClassLoader loader = Person.class.getClassLoader();
                    CharSequence name = (CharSequence) source.readValue(loader);
                    String key = source.readString();
                    boolean important = source.readInt() != 0;
                    String uri = source.readString();
                    return new Person.Builder()
                            .setName(name)
                            .setKey(key)
                            .setImportant(important)
                            .setUri(uri)
                            .build();
                }

                @Override
                public Person[] newArray(int size) {
                    return new Person[size];
                }
            };

    public static final class Builder {
        CharSequence mName;
        String mKey;
        boolean mImportant;
        String mUri;

        public Builder() {
        }

        public Builder(Person person) {
            if (person != null) {
                mName = person.mName;
                mKey = person.mKey;
                mImportant = person.mImportant;
                mUri = person.mUri;
            }
        }

        public Builder setName(CharSequence name) {
            mName = name;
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

        public Builder setUri(String uri) {
            mUri = uri;
            return this;
        }

        public Person build() {
            return new Person(this);
        }
    }
}