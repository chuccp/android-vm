package android.app;

import android.content.Context;
import android.util.AttributeSet;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;

import java.util.ArrayList;
import java.util.List;

/** Activity-scoped fragment list and transaction factory. */
public class FragmentManager {
    public interface OnBackStackChangedListener {
        void onBackStackChanged();
    }

    private final Activity mHost;
    private final ArrayList<Fragment> mFragments = new ArrayList<>();
    private int mNextTransactionId;
    private boolean mActivityCreated;
    private boolean mHostStarted;
    private boolean mHostResumed;

    FragmentManager(Activity host) {
        mHost = host;
    }

    public FragmentTransaction beginTransaction() {
        return new FragmentTransaction(this);
    }

    public Fragment findFragmentByTag(String tag) {
        if (tag == null) return null;
        for (Fragment fragment : mFragments) {
            if (tag.equals(fragment.mTag)) return fragment;
        }
        return null;
    }

    public Fragment findFragmentById(int id) {
        for (Fragment fragment : mFragments) {
            if (fragment.mFragmentId == id || fragment.mContainerId == id) return fragment;
        }
        return null;
    }

    List<Fragment> fragmentsInContainer(int containerId) {
        List<Fragment> result = new ArrayList<>();
        for (Fragment fragment : mFragments) {
            if (fragment.mContainerId == containerId || fragment.mFragmentId == containerId) {
                result.add(fragment);
            }
        }
        return result;
    }

    void removeFragment(Fragment fragment) {
        if (fragment == null || !mFragments.remove(fragment)) return;
        fragment.mRemoving = true;
        if (fragment.mResumed) {
            fragment.mResumed = false;
            fragment.onPause();
        }
        if (fragment.mStarted) {
            fragment.mStarted = false;
            fragment.onStop();
        }
        if (fragment.mViewCreated) {
            fragment.mViewCreated = false;
            View view = fragment.mView;
            if (view != null && fragment.mContainer != null &&
                    view.getParent() == fragment.mContainer) {
                fragment.mContainer.removeView(view);
            }
            fragment.mViewAttached = false;
            fragment.onDestroyView();
        }
        if (fragment.mCreated) {
            fragment.mCreated = false;
            fragment.onDestroy();
        }
        if (fragment.mAttached) {
            fragment.mAttached = false;
            fragment.onDetach();
        }
        fragment.mAdded = false;
        fragment.mView = null;
    }

    public boolean executePendingTransactions() {
        return true;
    }

    public boolean isDestroyed() {
        return false;
    }

    public List<Fragment> getFragments() {
        return new ArrayList<>(mFragments);
    }

    public void popBackStack() {
    }

    public boolean popBackStackImmediate() {
        return false;
    }

    public void addOnBackStackChangedListener(OnBackStackChangedListener listener) {
    }

    public void removeOnBackStackChangedListener(OnBackStackChangedListener listener) {
    }

    Activity hostActivity() {
        return mHost;
    }

    int nextTransactionId() {
        return ++mNextTransactionId;
    }

    static View inflateFragment(Activity activity, String fname, int id, String tag,
            LayoutInflater inflater, ViewGroup parent, AttributeSet attrs) {
        if (activity == null || fname == null || fname.isEmpty()) return null;
        Fragment fragment = Fragment.instantiate(activity, fname);
        FragmentManager manager = activity.getFragmentManager();
        fragment.mActivity = activity;
        fragment.mContext = activity;
        fragment.mFragmentManager = manager;
        fragment.mFragmentId = id;
        fragment.mContainerId = id;
        fragment.mTag = tag;
        fragment.mFromLayout = true;
        fragment.mAdded = true;
        if (attrs != null) fragment.onInflate((Context) activity, attrs, null);
        FrameLayout container = new FrameLayout(activity);
        if (id != 0) container.setId(id);
        fragment.mContainer = container;
        manager.mFragments.add(fragment);
        return container;
    }

    void setHostState(boolean viewAttached, boolean created, boolean started, boolean resumed) {
        mActivityCreated = viewAttached && created;
        mHostStarted = started;
        mHostResumed = resumed;
    }

    void attachAndDispatch(Fragment fragment) {
        if (fragment == null) return;
        if (!mFragments.contains(fragment)) mFragments.add(fragment);
        fragment.mFragmentManager = this;
        fragment.mAdded = true;
        if (mHost != null) {
            fragment.mActivity = mHost;
            fragment.mContext = mHost;
        }
        if (mActivityCreated) {
            attachFragment(fragment);
            createFragment(fragment);
            if (mHostStarted) startFragment(fragment);
            if (mHostResumed) resumeFragment(fragment);
        }
    }

    void dispatchActivityCreated() {
        mActivityCreated = true;
        for (Fragment fragment : new ArrayList<>(mFragments)) {
            attachFragment(fragment);
            createFragment(fragment);
        }
    }

    void dispatchStart() {
        mHostStarted = true;
        for (Fragment fragment : new ArrayList<>(mFragments)) {
            attachFragment(fragment);
            createFragment(fragment);
            startFragment(fragment);
        }
    }

    void dispatchResume() {
        mHostResumed = true;
        for (Fragment fragment : new ArrayList<>(mFragments)) {
            attachFragment(fragment);
            createFragment(fragment);
            startFragment(fragment);
            resumeFragment(fragment);
        }
    }

    void dispatchPause() {
        mHostResumed = false;
        for (Fragment fragment : new ArrayList<>(mFragments)) {
            if (!fragment.mResumed) continue;
            fragment.mResumed = false;
            fragment.onPause();
        }
    }

    void dispatchStop() {
        mHostStarted = false;
        for (Fragment fragment : new ArrayList<>(mFragments)) {
            if (!fragment.mStarted) continue;
            fragment.mStarted = false;
            fragment.onStop();
        }
    }

    void dispatchDestroy() {
        mActivityCreated = false;
        mHostStarted = false;
        mHostResumed = false;
        for (Fragment fragment : new ArrayList<>(mFragments)) {
            if (fragment.mViewCreated) {
                fragment.mViewCreated = false;
                fragment.onDestroyView();
            }
            if (fragment.mCreated) {
                fragment.mCreated = false;
                fragment.onDestroy();
            }
            if (fragment.mAttached) {
                fragment.mAttached = false;
                fragment.onDetach();
            }
        }
    }

    private void attachFragment(Fragment fragment) {
        if (fragment.mAttached) return;
        fragment.mFragmentManager = this;
        if (mHost != null) {
            fragment.mActivity = mHost;
            fragment.mContext = mHost;
        }
        fragment.mAdded = true;
        fragment.onAttach(fragment.mContext);
        fragment.mAttached = true;
    }

    private void createFragment(Fragment fragment) {
        if (!fragment.mAttached) attachFragment(fragment);
        if (!fragment.mCreated) {
            fragment.onCreate(fragment.mSavedFragmentState);
            fragment.mCreated = true;
        }
        if (fragment.mViewCreated) return;
        if (fragment.mContainer == null && fragment.mContainerId != 0 && mHost != null) {
            View container = mHost.findViewById(fragment.mContainerId);
            if (container instanceof ViewGroup) fragment.mContainer = (ViewGroup) container;
        }
        LayoutInflater inflater = mHost != null
                ? LayoutInflater.from(mHost) : LayoutInflater.from(fragment.mContext);
        View view = fragment.onCreateView(inflater, fragment.mContainer,
                fragment.mSavedFragmentState);
        fragment.mView = view;
        if (view != null && fragment.mContainer != null && view.getParent() == null) {
            fragment.mContainer.addView(view);
            fragment.mViewAttached = true;
        }
        if (fragment.mChildFragmentManager != null) {
            fragment.mChildFragmentManager.dispatchActivityCreated();
            if (fragment.mStarted) fragment.mChildFragmentManager.dispatchStart();
            if (fragment.mResumed) fragment.mChildFragmentManager.dispatchResume();
        }
        fragment.mViewCreated = true;
        fragment.onViewCreated(view, fragment.mSavedFragmentState);
        fragment.onActivityCreated(fragment.mSavedFragmentState);
    }

    private void startFragment(Fragment fragment) {
        if (!fragment.mCreated) createFragment(fragment);
        if (fragment.mStarted) return;
        fragment.mStarted = true;
        fragment.onStart();
        if (fragment.mChildFragmentManager != null) {
            fragment.mChildFragmentManager.dispatchStart();
        }
    }

    private void resumeFragment(Fragment fragment) {
        if (!fragment.mStarted) startFragment(fragment);
        if (fragment.mResumed) return;
        fragment.mResumed = true;
        fragment.onResume();
        if (fragment.mChildFragmentManager != null) {
            fragment.mChildFragmentManager.dispatchResume();
        }
    }

    public class FragmentLifecycleCallbacks {


        public FragmentLifecycleCallbacks() {
        }

        public void onFragmentPreAttached(android.app.FragmentManager a0, android.app.Fragment a1, android.content.Context a2) {
        }

        public void onFragmentAttached(android.app.FragmentManager a0, android.app.Fragment a1, android.content.Context a2) {
        }

        public void onFragmentPreCreated(android.app.FragmentManager a0, android.app.Fragment a1, android.os.Bundle a2) {
        }

        public void onFragmentCreated(android.app.FragmentManager a0, android.app.Fragment a1, android.os.Bundle a2) {
        }

        public void onFragmentActivityCreated(android.app.FragmentManager a0, android.app.Fragment a1, android.os.Bundle a2) {
        }

        public void onFragmentViewCreated(android.app.FragmentManager a0, android.app.Fragment a1, android.view.View a2, android.os.Bundle a3) {
        }

        public void onFragmentStarted(android.app.FragmentManager a0, android.app.Fragment a1) {
        }

        public void onFragmentResumed(android.app.FragmentManager a0, android.app.Fragment a1) {
        }

        public void onFragmentPaused(android.app.FragmentManager a0, android.app.Fragment a1) {
        }

        public void onFragmentStopped(android.app.FragmentManager a0, android.app.Fragment a1) {
        }

        public void onFragmentSaveInstanceState(android.app.FragmentManager a0, android.app.Fragment a1, android.os.Bundle a2) {
        }

        public void onFragmentViewDestroyed(android.app.FragmentManager a0, android.app.Fragment a1) {
        }

        public void onFragmentDestroyed(android.app.FragmentManager a0, android.app.Fragment a1) {
        }

        public void onFragmentDetached(android.app.FragmentManager a0, android.app.Fragment a1) {
        }
    }
}
