package android.app;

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
            if (fragment.mFragmentId == id) return fragment;
        }
        return null;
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

    void attachAndDispatch(Fragment fragment) {
        fragment.mFragmentManager = this;
        if (mHost != null) {
            fragment.mActivity = mHost;
            fragment.mContext = mHost;
        }
        mFragments.add(fragment);
        fragment.mAdded = true;
        ContextDispatch.attach(fragment, fragment.mContext);
        fragment.onCreate(null);
        fragment.onActivityCreated(null);
    }

    private static final class ContextDispatch {
        static void attach(Fragment fragment, android.content.Context context) {
            fragment.onAttach(context);
        }
    }
}
