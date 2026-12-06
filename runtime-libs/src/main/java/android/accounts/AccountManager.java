package android.accounts;

import android.content.Context;

/** VM projection for the device account service. */
public class AccountManager {
    private static final AccountManager INSTANCE = new AccountManager();
    private static final Account[] NO_ACCOUNTS = new Account[0];
    private static Account[] accounts = NO_ACCOUNTS;
    private static final java.util.HashMap<String, String> passwords =
        new java.util.HashMap<String, String>();
    private static final java.util.HashMap<String, String> userData =
        new java.util.HashMap<String, String>();
    private static final java.util.HashMap<String, String> authTokens =
        new java.util.HashMap<String, String>();

    public static AccountManager get(Context context) {
        return INSTANCE;
    }

    public synchronized Account[] getAccounts() {
        return accounts.clone();
    }

    public synchronized Account[] getAccountsByType(String type) {
        Account[] result = new Account[accounts.length];
        int count = 0;
        for (Account account : accounts) {
            if (account.type.equals(type)) result[count++] = account;
        }
        if (count == 0) return NO_ACCOUNTS;
        Account[] exact = new Account[count];
        System.arraycopy(result, 0, exact, 0, count);
        return exact;
    }

    public synchronized boolean addAccountExplicitly(
            Account account, String password, android.os.Bundle userdata) {
        if (account == null) throw new IllegalArgumentException("account");
        for (Account existing : accounts) {
            if (existing.name.equals(account.name) &&
                    existing.type.equals(account.type)) {
                return false;
            }
        }
        Account[] next = new Account[accounts.length + 1];
        System.arraycopy(accounts, 0, next, 0, accounts.length);
        next[accounts.length] = account;
        accounts = next;
        passwords.put(key(account), password);
        return true;
    }

    public synchronized String getPassword(Account account) {
        return passwords.get(key(account));
    }

    public synchronized void setUserData(
            Account account, String key, String value) {
        userData.put(key(account) + "\n" + key, value);
    }

    public synchronized String getUserData(Account account, String key) {
        return userData.get(key(account) + "\n" + key);
    }

    public synchronized void setAuthToken(
            Account account, String type, String token) {
        authTokens.put(key(account) + "\n" + type, token);
    }

    public synchronized String peekAuthToken(Account account, String type) {
        return authTokens.get(key(account) + "\n" + type);
    }

    private static String key(Account account) {
        return account.type + "\n" + account.name;
    }

}
