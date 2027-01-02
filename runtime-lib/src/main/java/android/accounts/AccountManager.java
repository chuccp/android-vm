package android.accounts;

import android.content.Context;
import android.os.Bundle;
import android.os.Handler;

import java.io.IOException;

/**
 * Android AccountManager facade. Guest has no system account service, so the
 * account list is empty and mutable credential storage is process-local.
 */
public class AccountManager {
    public static final String KEY_ACCOUNT_NAME = "authAccount";
    public static final String KEY_ACCOUNT_TYPE = "accountType";
    public static final String KEY_AUTHTOKEN = "authtoken";
    public static final String KEY_PASSWORD = "password";
    public static final String KEY_ACCOUNT_AUTHENTICATOR_RESPONSE = "accountAuthenticatorResponse";
    public static final String KEY_INTENT = "intent";
    public static final String KEY_ACCOUNTS = "accounts";
    public static final String KEY_ACCOUNT_TYPES = "account_types";
    public static final String KEY_AUTHENTICATOR_TYPES = "authenticator_types";
    public static final String KEY_USERDATA = "userdata";
    public static final String ACTION_AUTHENTICATOR_INTENT = "android.accounts.AccountAuthenticator";
    public static final String AUTHENTICATOR_META_DATA_NAME = "android.accounts.AccountAuthenticator";
    public static final String AUTHENTICATOR_ATTRIBUTES_NAME = "account-authenticator";
    public static final String LOGIN_ACCOUNTS_CHANGED_ACTION = "android.accounts.LOGIN_ACCOUNTS_CHANGED";
    public static final String ACCOUNT_REMOVED = "android.accounts.accountremoved";
    public static final String ACCOUNT_ADDED = "android.accounts.accountadded";
    public static final String ACTION_ACCOUNT_REMOVED = "android.accounts.action.ACCOUNT_REMOVED";
    public static final String ACTION_ACCOUNT_ADDED = "android.accounts.action.ACCOUNT_ADDED";

    private static final Account[] EMPTY = new Account[0];
    private static AccountManager sInstance;

    private final Context mContext;

    private AccountManager(Context context) {
        mContext = context == null ? null : context.getApplicationContext();
    }

    public static AccountManager get(Context context) {
        if (context == null) throw new IllegalArgumentException("context is null");
        synchronized (AccountManager.class) {
            if (sInstance == null) sInstance = new AccountManager(context);
            return sInstance;
        }
    }

    public Account[] getAccounts() { return EMPTY; }
    public boolean addAccountExplicitly(Account account, String password, Bundle userdata) {
        return account != null;
    }

    public boolean addAccountExplicitly(Account account, String password, Bundle userdata,
            java.util.Map<String, Integer> visibility) {
        return account != null;
    }

    public boolean removeAccountExplicitly(Account account) {
        return false;
    }


    public Account[] getAccountsByType(String type) { return EMPTY; }

    public Account[] getAccountsByTypeForPackage(String type, String packageName) { return EMPTY; }

    public Account[] getAccountsByTypeAndFeatures(String type, String[] features,
            OnAccountsUpdateListener listener, Handler handler) {
        if (listener != null) listener.onAccountsUpdated(EMPTY);
        return EMPTY;
    }

    public void addOnAccountsUpdatedListener(OnAccountsUpdateListener listener, Handler handler,
            boolean updateImmediately) {
        addOnAccountsUpdatedListener(listener, handler, updateImmediately, null);
    }

    public void addOnAccountsUpdatedListener(OnAccountsUpdateListener listener, Handler handler,
            boolean updateImmediately, String[] accountTypes) {
        if (listener != null && updateImmediately) listener.onAccountsUpdated(EMPTY);
    }

    public void removeOnAccountsUpdatedListener(OnAccountsUpdateListener listener) {}

    public boolean hasFeatures(Account account, String[] features, Handler handler)
            throws IOException {
        return false;
    }

    public Bundle hasFeatures(Account account, String[] features)
            throws IOException {
        Bundle b = new Bundle();
        b.putBoolean("booleanResult", false);
        return b;
    }

    public AuthenticatorDescription[] getAuthenticatorTypes() {
        return new AuthenticatorDescription[0];
    }

    public String getPassword(Account account) { return null; }

    public String getUserData(Account account, String key) { return null; }

    public boolean setUserData(Account account, String key, String value) { return false; }

    public String peekAuthToken(Account account, String authTokenType) { return null; }

    public void invalidateAuthToken(String accountType, String authToken) {}

    public void setAuthToken(Account account, String authTokenType, String authToken) {}

    public void setPassword(Account account, String password) {}

    public String blockingGetAuthToken(Account account, String authTokenType,
            boolean notifyAuthFailure) throws IOException {
        return null;
    }

    public void clearPassword(Account account) {}

    public Bundle getAuthToken(Account account, String authTokenType, Bundle options)
            throws IOException {
        return null;
    }

    protected void postToMainThread(Runnable runnable) {
        if (runnable != null) runnable.run();
    }
}
