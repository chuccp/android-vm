package android.content.pm;

import android.content.ComponentName;
import android.content.Intent;
import android.content.LocusId;
import android.graphics.drawable.Icon;
import android.os.PersistableBundle;

import java.util.HashSet;
import java.util.Set;

/**
 * Guest-side ShortcutInfo model (AOSP public surface subset).
 * The constants must match android.content.pm.ShortcutManager.
 */
public class ShortcutInfo {
    public static final int DISABLED_REASON_NOT_DISABLED = 0;
    public static final int DISABLED_REASON_BY_USER_SELECT = 1;
    public static final int DISABLED_REASON_APP_DISABLED = 2;
    public static final int DISABLED_REASON_BACKUP_NOT_SUPPORTED = 3;
    public static final int DISABLED_REASON_VERSION_LOWER = 4;
    public static final int DISABLED_REASON_POLICY_CHANGE = 5;
    public static final int DISABLED_REASON_OTHER = 6;

    String mId;
    String mPackageName;
    CharSequence mShortLabel;
    CharSequence mLongLabel;
    CharSequence mDisabledMessage;
    ComponentName mActivity;
    Intent mIntent;
    Intent[] mIntents;
    Icon mIcon = null;
    Set<String> mCategories = null;
    PersistableBundle mExtras = null;
    int mRank = 0;
    boolean mEnabled = true;
    boolean mLongLived = false;
    int mDisabledReason = DISABLED_REASON_NOT_DISABLED;
    int mStartingTheme = 0;
    boolean mImmutable = false;
    LocusId mLocusId;

    public ShortcutInfo() {
    }

    private ShortcutInfo(Builder b) {
        mId = b.mId;
        mPackageName = b.mPackageName;
        mShortLabel = b.mShortLabel;
        mLongLabel = b.mLongLabel;
        mDisabledMessage = b.mDisabledMessage;
        mActivity = b.mActivity;
        mIntent = b.mIntent;
        mIntents = b.mIntents;
        mIcon = b.mIcon;
        mCategories = b.mCategories == null ? null : new HashSet<String>(b.mCategories);
        mExtras = b.mExtras;
        mRank = b.mRank;
        mEnabled = b.mEnabled;
        mLongLived = b.mLongLived;
        mStartingTheme = b.mStartingTheme;
        mImmutable = b.mImmutable;
        mLocusId = b.mLocusId;
    }

    public String getId() { return mId; }
    public String getPackage() { return mPackageName; }
    public CharSequence getShortLabel() { return mShortLabel; }
    public CharSequence getLongLabel() { return mLongLabel; }
    public CharSequence getDisabledMessage() { return mDisabledMessage; }
    public int getDisabledReason() { return mDisabledReason; }
    public ComponentName getActivity() { return mActivity; }
    public Intent getIntent() { return mIntent; }
    public Intent[] getIntents() { return mIntents; }
    public Icon getIcon() { return mIcon; }
    public Set<String> getCategories() { return mCategories; }
    public PersistableBundle getExtras() { return mExtras; }
    public int getRank() { return mRank; }
    public boolean isEnabled() { return mEnabled; }
    public boolean isLongLived() { return mLongLived; }
    public int getStartingTheme() { return mStartingTheme; }
    public LocusId getLocusId() { return mLocusId; }
    public boolean isImmutable() { return mImmutable; }
    public boolean hasKeyFieldsOnly() { return false; }

    public static class Builder {
        private final String mId;
        private final String mPackageName;
        private CharSequence mShortLabel;
        private CharSequence mLongLabel;
        private CharSequence mDisabledMessage;
        private ComponentName mActivity;
        private Intent mIntent;
        private Intent[] mIntents;
        private Icon mIcon;
        private Set<String> mCategories;
        private PersistableBundle mExtras;
        private int mRank;
        private boolean mEnabled = true;
        private boolean mLongLived;
        private int mStartingTheme;
        private boolean mImmutable;
        private LocusId mLocusId;

        public Builder(android.content.Context context, String id) {
            mId = id;
            mPackageName = context == null ? null : context.getPackageName();
        }

        public Builder setLocusId(LocusId locusId) {
            mLocusId = locusId;
            return this;
        }

        public Builder setActivity(ComponentName activity) {
            mActivity = activity;
            return this;
        }

        public Builder setIcon(Icon icon) {
            mIcon = icon;
            return this;
        }

        public Builder setStartingTheme(int theme) {
            mStartingTheme = theme;
            return this;
        }

        public Builder setImmutable(boolean immutable) {
            mImmutable = immutable;
            return this;
        }

        public Builder setShortLabel(CharSequence shortLabel) {
            mShortLabel = shortLabel;
            return this;
        }

        public Builder setLongLabel(CharSequence longLabel) {
            mLongLabel = longLabel;
            return this;
        }

        public Builder setDisabledMessage(CharSequence disabledMessage) {
            mDisabledMessage = disabledMessage;
            return this;
        }

        public Builder setCategories(Set<String> categories) {
            mCategories = categories == null ? null : new HashSet<String>(categories);
            return this;
        }

        public Builder setIntent(Intent intent) {
            mIntent = intent;
            return this;
        }

        public Builder setIntents(Intent[] intents) {
            mIntents = intents;
            return this;
        }

        public Builder setPerson(android.app.Person person) {
            return this;
        }

        public Builder setPersons(android.app.Person[] persons) {
            return this;
        }

        public Builder setLongLived(boolean longLived) {
            mLongLived = longLived;
            return this;
        }

        public Builder setRank(int rank) {
            mRank = rank;
            return this;
        }

        public Builder setExtras(PersistableBundle extras) {
            mExtras = extras;
            return this;
        }

        public Builder addCapabilityBinding(Capability capability, CapabilityParams params) {
            return this;
        }

        public Builder setExcludedFromSurfaces(int surfaces) {
            return this;
        }

        public ShortcutInfo build() {
            return new ShortcutInfo(this);
        }
    }
}
