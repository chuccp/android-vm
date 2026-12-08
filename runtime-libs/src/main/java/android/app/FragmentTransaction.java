package android.app;

import java.util.ArrayList;

/** Collected Fragment operations. In this runtime commit applies immediately. */
public class FragmentTransaction {
    private final FragmentManager mManager;
    private final ArrayList<Fragment> mAdds = new ArrayList<>();

    FragmentTransaction(FragmentManager manager) {
        mManager = manager;
    }

    public FragmentTransaction add(int containerViewId, Fragment fragment, String tag) {
        prepare(fragment, containerViewId, tag);
        return this;
    }

    public FragmentTransaction add(int containerViewId, Fragment fragment) {
        return add(containerViewId, fragment, null);
    }

    public FragmentTransaction add(Fragment fragment, String tag) {
        return add(0, fragment, tag);
    }

    public FragmentTransaction remove(Fragment fragment) {
        return this;
    }

    public FragmentTransaction replace(int containerViewId, Fragment fragment, String tag) {
        return this;
    }

    public FragmentTransaction replace(int containerViewId, Fragment fragment) {
        return this;
    }

    public FragmentTransaction hide(Fragment fragment) {
        return this;
    }

    public FragmentTransaction show(Fragment fragment) {
        return this;
    }

    public FragmentTransaction detach(Fragment fragment) {
        return this;
    }

    public FragmentTransaction attach(Fragment fragment) {
        return this;
    }

    public FragmentTransaction addToBackStack(String name) {
        return this;
    }

    public FragmentTransaction setReorderingAllowed(boolean reorderingAllowed) {
        return this;
    }

    public FragmentTransaction setCustomAnimations(int enter, int exit, int popEnter, int popExit) {
        return this;
    }

    public FragmentTransaction setCustomAnimations(int enter, int exit) {
        return this;
    }

    public void runOnCommit(Runnable runnable) {
    }

    public int commit() {
        for (Fragment fragment : mAdds) mManager.attachAndDispatch(fragment);
        mAdds.clear();
        return mManager.nextTransactionId();
    }

    public int commitAllowingStateLoss() {
        return commit();
    }

    private void prepare(Fragment fragment, int containerId, String tag) {
        if (fragment == null) {
            throw new IllegalArgumentException("FragmentTransaction.add: null fragment");
        }
        if (containerId != 0) fragment.mContainerId = containerId;
        if (tag != null) fragment.mTag = tag;
        mAdds.add(fragment);
    }
}
