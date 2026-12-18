package android.accounts;

/** Callback for account list changes. */
public interface OnAccountsUpdateListener {
    void onAccountsUpdated(Account[] accounts);
}
