package android.app;

import android.content.Context;
import android.content.Intent;
import android.content.res.Resources;
import android.os.Bundle;
import android.os.Parcelable;
import android.view.LayoutInflater;
import android.view.View;

/** Platform Fragment state and default lifecycle semantics. */
public class Fragment {
    Activity mActivity;
    Context mContext;
    int mFragmentId;
    int mContainerId;
    String mTag;
    Bundle mArguments;
    Fragment mParentFragment;
    FragmentManager mChildFragmentManager;
    FragmentManager mFragmentManager;
    View mView;
    boolean mRetainInstance;
    boolean mHidden;
    boolean mAdded;
    boolean mDetached;
    boolean mRemoving;
    boolean mMenuVisible = true;
    boolean mUserVisibleHint = true;
    Bundle mSavedFragmentState;
    Parcelable mSavedViewState;

    public Fragment() {
    }

    public final Activity getActivity() {
        return mActivity;
    }

    public Context getContext() {
        return mContext != null ? mContext : mActivity;
    }

    public final View getView() {
        return mView;
    }

    public final int getId() {
        return mFragmentId;
    }

    public final String getTag() {
        return mTag;
    }

    public void setArguments(Bundle arguments) {
        mArguments = arguments;
    }

    public final Bundle getArguments() {
        return mArguments;
    }

    public void setRetainInstance(boolean retain) {
        mRetainInstance = retain;
    }

    public final boolean getRetainInstance() {
        return mRetainInstance;
    }

    public final boolean isAdded() {
        return mAdded;
    }

    public final boolean isHidden() {
        return mHidden;
    }

    public final boolean isDetached() {
        return mDetached;
    }

    public final boolean isRemoving() {
        return mRemoving;
    }

    public final boolean isVisible() {
        return mAdded && !mHidden && mView != null;
    }

    public final boolean isResumed() {
        return false;
    }

    public final boolean isInLayout() {
        return false;
    }

    public final FragmentManager getFragmentManager() {
        if (mFragmentManager == null && mActivity != null) {
            mFragmentManager = mActivity.getFragmentManager();
        }
        return mFragmentManager;
    }

    public final FragmentManager getChildFragmentManager() {
        if (mChildFragmentManager == null) mChildFragmentManager = new FragmentManager(null);
        return mChildFragmentManager;
    }

    public final Fragment getParentFragment() {
        return mParentFragment;
    }

    public final Resources getResources() {
        if (mActivity != null) return mActivity.getResources();
        return mContext.getResources();
    }

    public void startActivity(Intent intent) {
        Context context = getContext();
        if (context != null) context.startActivity(intent);
    }

    public final String getString(int resId) {
        return getResources().getString(resId);
    }

    public final CharSequence getText(int resId) {
        return getResources().getText(resId);
    }

    public LayoutInflater getLayoutInflater(Bundle savedInstanceState) {
        Context context = getContext();
        return context != null ? LayoutInflater.from(context) : null;
    }

    public void setUserVisibleHint(boolean visible) {
        mUserVisibleHint = visible;
    }

    public boolean getUserVisibleHint() {
        return mUserVisibleHint;
    }

    public void setMenuVisibility(boolean visible) {
        mMenuVisible = visible;
    }

    public void registerForContextMenu(View view) {
    }

    public void unregisterForContextMenu(View view) {
    }

    public void onAttach(Context context) {
    }

    public void onAttach(Activity activity) {
    }

    public void onCreate(Bundle savedInstanceState) {
    }

    public View onCreateView(LayoutInflater inflater, android.view.ViewGroup viewGroup,
                             Bundle savedInstanceState) {
        return null;
    }

    public void onViewCreated(View view, Bundle savedInstanceState) {
    }

    public void onActivityCreated(Bundle savedInstanceState) {
    }

    public void onViewStateRestored(Bundle savedInstanceState) {
    }

    public void onStart() {
    }

    public void onResume() {
    }

    public void onPause() {
    }

    public void onStop() {
    }

    public void onDestroyView() {
    }

    public void onDestroy() {
    }

    public void onDetach() {
    }

    public void onSaveInstanceState(Bundle outState) {
    }

    public void onConfigurationChanged(android.content.res.Configuration newConfig) {
    }

    public void onLowMemory() {
    }

    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] results) {
    }

    public void dump(String prefix, java.io.FileDescriptor fd, java.io.PrintWriter writer,
                     String[] args) {
    }

    public class SavedState implements android.os.Parcelable {

        public static final android.os.Parcelable.ClassLoaderCreator CREATOR = null;

        public SavedState() {
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }
    }
}
