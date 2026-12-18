package android.preference;

/**
 * Guest 侧 android.preference.PreferenceActivity（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class PreferenceActivity extends android.app.ListActivity implements android.preference.PreferenceFragment.OnPreferenceStartFragmentCallback {

    public static final java.lang.String EXTRA_NO_HEADERS = ":android:no_headers";
    public static final java.lang.String EXTRA_SHOW_FRAGMENT = ":android:show_fragment";
    public static final java.lang.String EXTRA_SHOW_FRAGMENT_ARGUMENTS = ":android:show_fragment_args";
    public static final java.lang.String EXTRA_SHOW_FRAGMENT_SHORT_TITLE = ":android:show_fragment_short_title";
    public static final java.lang.String EXTRA_SHOW_FRAGMENT_TITLE = ":android:show_fragment_title";
    public static final long HEADER_ID_UNDEFINED = -1L;

    public PreferenceActivity() {
    }

    public boolean onOptionsItemSelected(android.view.MenuItem a0) {
        return false;
    }

    public void onCreate(android.os.Bundle a0) {
    }

    public void onBackPressed() {
    }

    public boolean hasHeaders() {
        return false;
    }

    public boolean isMultiPane() {
        return false;
    }

    public boolean onIsMultiPane() {
        return false;
    }

    public boolean onIsHidingHeaders() {
        return false;
    }

    public android.preference.PreferenceActivity.Header onGetInitialHeader() {
        return null;
    }

    public android.preference.PreferenceActivity.Header onGetNewHeader() {
        return null;
    }

    public void onBuildHeaders(java.util.List a0) {
    }

    public void invalidateHeaders() {
    }

    public void loadHeadersFromResource(int a0, java.util.List a1) {
    }

    public boolean isValidFragment(java.lang.String a0) {
        return false;
    }

    public void setListFooter(android.view.View a0) {
    }

    public void onStop() {
    }

    public void onDestroy() {
    }

    public void onSaveInstanceState(android.os.Bundle a0) {
    }

    public void onRestoreInstanceState(android.os.Bundle a0) {
    }

    public void onActivityResult(int a0, int a1, android.content.Intent a2) {
    }

    public void onContentChanged() {
    }

    public void onListItemClick(android.widget.ListView a0, android.view.View a1, int a2, long a3) {
    }

    public void onHeaderClick(android.preference.PreferenceActivity.Header a0, int a1) {
    }

    public android.content.Intent onBuildStartFragmentIntent(java.lang.String a0, android.os.Bundle a1, int a2, int a3) {
        return null;
    }

    public void startWithFragment(java.lang.String a0, android.os.Bundle a1, android.app.Fragment a2, int a3) {
    }

    public void startWithFragment(java.lang.String a0, android.os.Bundle a1, android.app.Fragment a2, int a3, int a4, int a5) {
    }

    public void showBreadCrumbs(java.lang.CharSequence a0, java.lang.CharSequence a1) {
    }

    public void setParentTitle(java.lang.CharSequence a0, java.lang.CharSequence a1, android.view.View.OnClickListener a2) {
    }

    public void switchToHeader(java.lang.String a0, android.os.Bundle a1) {
    }

    public void switchToHeader(android.preference.PreferenceActivity.Header a0) {
    }

    public void startPreferenceFragment(android.app.Fragment a0, boolean a1) {
    }

    public void startPreferencePanel(java.lang.String a0, android.os.Bundle a1, int a2, java.lang.CharSequence a3, android.app.Fragment a4, int a5) {
    }

    public void finishPreferencePanel(android.app.Fragment a0, int a1, android.content.Intent a2) {
    }

    public boolean onPreferenceStartFragment(android.preference.PreferenceFragment a0, android.preference.Preference a1) {
        return false;
    }

    public android.preference.PreferenceManager getPreferenceManager() {
        return null;
    }

    public void setPreferenceScreen(android.preference.PreferenceScreen a0) {
    }

    public android.preference.PreferenceScreen getPreferenceScreen() {
        return null;
    }

    public void addPreferencesFromIntent(android.content.Intent a0) {
    }

    public void addPreferencesFromResource(int a0) {
    }

    public boolean onPreferenceTreeClick(android.preference.PreferenceScreen a0, android.preference.Preference a1) {
        return false;
    }

    public android.preference.Preference findPreference(java.lang.CharSequence a0) {
        return null;
    }

    public void onNewIntent(android.content.Intent a0) {
    }

    public final class Header implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;
        public java.lang.CharSequence breadCrumbShortTitle = null;
        public int breadCrumbShortTitleRes = 0;
        public java.lang.CharSequence breadCrumbTitle = null;
        public int breadCrumbTitleRes = 0;
        public android.os.Bundle extras = null;
        public java.lang.String fragment = null;
        public android.os.Bundle fragmentArguments = null;
        public int iconRes = 0;
        public long id = 0L;
        public android.content.Intent intent = null;
        public java.lang.CharSequence summary = null;
        public int summaryRes = 0;
        public java.lang.CharSequence title = null;
        public int titleRes = 0;

        public Header() {
        }

        public java.lang.CharSequence getTitle(android.content.res.Resources a0) {
            return null;
        }

        public java.lang.CharSequence getSummary(android.content.res.Resources a0) {
            return null;
        }

        public java.lang.CharSequence getBreadCrumbTitle(android.content.res.Resources a0) {
            return null;
        }

        public java.lang.CharSequence getBreadCrumbShortTitle(android.content.res.Resources a0) {
            return null;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public void readFromParcel(android.os.Parcel a0) {
        }
    }
}
