package android.preference;

/**
 * Guest 侧 android.preference.Preference（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Preference implements java.lang.Comparable<Preference> {

    public static final int DEFAULT_ORDER = 2147483647;

    public Preference() {
    }

    public Preference(android.content.Context a0, android.util.AttributeSet a1, int a2, int a3) {
    }

    public Preference(android.content.Context a0, android.util.AttributeSet a1, int a2) {
    }

    public Preference(android.content.Context a0, android.util.AttributeSet a1) {
    }

    public Preference(android.content.Context a0) {
    }

    public java.lang.Object onGetDefaultValue(android.content.res.TypedArray a0, int a1) {
        return null;
    }

    public void setIntent(android.content.Intent a0) {
    }

    public android.content.Intent getIntent() {
        return null;
    }

    public void setFragment(java.lang.String a0) {
    }

    public java.lang.String getFragment() {
        return null;
    }

    public void setPreferenceDataStore(android.preference.PreferenceDataStore a0) {
    }

    public android.preference.PreferenceDataStore getPreferenceDataStore() {
        return null;
    }

    public android.os.Bundle getExtras() {
        return null;
    }

    public android.os.Bundle peekExtras() {
        return null;
    }

    public void setLayoutResource(int a0) {
    }

    public int getLayoutResource() {
        return 0;
    }

    public void setWidgetLayoutResource(int a0) {
    }

    public int getWidgetLayoutResource() {
        return 0;
    }

    public android.view.View getView(android.view.View a0, android.view.ViewGroup a1) {
        return null;
    }

    public android.view.View onCreateView(android.view.ViewGroup a0) {
        return null;
    }

    public void onBindView(android.view.View a0) {
    }

    public void setOrder(int a0) {
    }

    public int getOrder() {
        return 0;
    }

    public void setTitle(java.lang.CharSequence a0) {
    }

    public void setTitle(int a0) {
    }

    public int getTitleRes() {
        return 0;
    }

    public java.lang.CharSequence getTitle() {
        return null;
    }

    public void setIcon(android.graphics.drawable.Drawable a0) {
    }

    public void setIcon(int a0) {
    }

    public android.graphics.drawable.Drawable getIcon() {
        return null;
    }

    public java.lang.CharSequence getSummary() {
        return null;
    }

    public void setSummary(java.lang.CharSequence a0) {
    }

    public void setSummary(int a0) {
    }

    public void setEnabled(boolean a0) {
    }

    public boolean isEnabled() {
        return false;
    }

    public void setSelectable(boolean a0) {
    }

    public boolean isSelectable() {
        return false;
    }

    public void setShouldDisableView(boolean a0) {
    }

    public boolean getShouldDisableView() {
        return false;
    }

    public void setRecycleEnabled(boolean a0) {
    }

    public boolean isRecycleEnabled() {
        return false;
    }

    public void setSingleLineTitle(boolean a0) {
    }

    public boolean isSingleLineTitle() {
        return false;
    }

    public void setIconSpaceReserved(boolean a0) {
    }

    public boolean isIconSpaceReserved() {
        return false;
    }

    public void onClick() {
    }

    public void setKey(java.lang.String a0) {
    }

    public java.lang.String getKey() {
        return null;
    }

    public boolean hasKey() {
        return false;
    }

    public boolean isPersistent() {
        return false;
    }

    public boolean shouldPersist() {
        return false;
    }

    public void setPersistent(boolean a0) {
    }

    public boolean callChangeListener(java.lang.Object a0) {
        return false;
    }

    public void setOnPreferenceChangeListener(android.preference.Preference.OnPreferenceChangeListener a0) {
    }

    public android.preference.Preference.OnPreferenceChangeListener getOnPreferenceChangeListener() {
        return null;
    }

    public void setOnPreferenceClickListener(android.preference.Preference.OnPreferenceClickListener a0) {
    }

    public android.preference.Preference.OnPreferenceClickListener getOnPreferenceClickListener() {
        return null;
    }

    public android.content.Context getContext() {
        return null;
    }

    public android.content.SharedPreferences getSharedPreferences() {
        return null;
    }

    public android.content.SharedPreferences$Editor getEditor() {
        return null;
    }

    public boolean shouldCommit() {
        return false;
    }

    public int compareTo(android.preference.Preference a0) {
        return 0;
    }

    public void notifyChanged() {
    }

    public void notifyHierarchyChanged() {
    }

    public android.preference.PreferenceManager getPreferenceManager() {
        return null;
    }

    public void onAttachedToHierarchy(android.preference.PreferenceManager a0) {
    }

    public void onAttachedToActivity() {
    }

    public android.preference.Preference findPreferenceInHierarchy(java.lang.String a0) {
        return null;
    }

    public void notifyDependencyChange(boolean a0) {
    }

    public void onDependencyChanged(android.preference.Preference a0, boolean a1) {
    }

    public void onParentChanged(android.preference.Preference a0, boolean a1) {
    }

    public boolean shouldDisableDependents() {
        return false;
    }

    public void setDependency(java.lang.String a0) {
    }

    public java.lang.String getDependency() {
        return null;
    }

    public android.preference.PreferenceGroup getParent() {
        return null;
    }

    public void onPrepareForRemoval() {
    }

    public void setDefaultValue(java.lang.Object a0) {
    }

    public void onSetInitialValue(boolean a0, java.lang.Object a1) {
    }

    public boolean persistString(java.lang.String a0) {
        return false;
    }

    public java.lang.String getPersistedString(java.lang.String a0) {
        return null;
    }

    public boolean persistStringSet(java.util.Set a0) {
        return false;
    }

    public java.util.Set getPersistedStringSet(java.util.Set a0) {
        return null;
    }

    public boolean persistInt(int a0) {
        return false;
    }

    public int getPersistedInt(int a0) {
        return 0;
    }

    public boolean persistFloat(float a0) {
        return false;
    }

    public float getPersistedFloat(float a0) {
        return 0.0f;
    }

    public boolean persistLong(long a0) {
        return false;
    }

    public long getPersistedLong(long a0) {
        return 0L;
    }

    public boolean persistBoolean(boolean a0) {
        return false;
    }

    public boolean getPersistedBoolean(boolean a0) {
        return false;
    }

    public java.lang.String toString() {
        return null;
    }

    public void saveHierarchyState(android.os.Bundle a0) {
    }

    public android.os.Parcelable onSaveInstanceState() {
        return null;
    }

    public void restoreHierarchyState(android.os.Bundle a0) {
    }

    public void onRestoreInstanceState(android.os.Parcelable a0) {
    }

    public class BaseSavedState extends android.view.AbsSavedState {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public BaseSavedState() {
        }

        public BaseSavedState(android.os.Parcel a0) {
        }

        public BaseSavedState(android.os.Parcelable a0) {
        }
    }

    public interface OnPreferenceChangeListener {

        default boolean onPreferenceChange(android.preference.Preference a0, java.lang.Object a1) {
            return false;
        }
    }

    public interface OnPreferenceClickListener {

        default boolean onPreferenceClick(android.preference.Preference a0) {
            return false;
        }
    }
}
