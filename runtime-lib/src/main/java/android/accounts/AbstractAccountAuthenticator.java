package android.accounts;

/**
 * Guest 侧 android.accounts.AbstractAccountAuthenticator（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AbstractAccountAuthenticator {

    public static final java.lang.String KEY_CUSTOM_TOKEN_EXPIRY = "android.accounts.expiry";

    public AbstractAccountAuthenticator() {
    }

    public AbstractAccountAuthenticator(android.content.Context a0) {
    }

    public android.os.IBinder getIBinder() {
        return null;
    }

    public android.os.Bundle editProperties(android.accounts.AccountAuthenticatorResponse a0, java.lang.String a1) {
        return null;
    }

    public android.os.Bundle addAccount(android.accounts.AccountAuthenticatorResponse a0, java.lang.String a1, java.lang.String a2, java.lang.String[] a3, android.os.Bundle a4) {
        return null;
    }

    public android.os.Bundle confirmCredentials(android.accounts.AccountAuthenticatorResponse a0, android.accounts.Account a1, android.os.Bundle a2) {
        return null;
    }

    public android.os.Bundle getAuthToken(android.accounts.AccountAuthenticatorResponse a0, android.accounts.Account a1, java.lang.String a2, android.os.Bundle a3) {
        return null;
    }

    public java.lang.String getAuthTokenLabel(java.lang.String a0) {
        return null;
    }

    public android.os.Bundle updateCredentials(android.accounts.AccountAuthenticatorResponse a0, android.accounts.Account a1, java.lang.String a2, android.os.Bundle a3) {
        return null;
    }

    public android.os.Bundle hasFeatures(android.accounts.AccountAuthenticatorResponse a0, android.accounts.Account a1, java.lang.String[] a2) {
        return null;
    }

    public android.os.Bundle getAccountRemovalAllowed(android.accounts.AccountAuthenticatorResponse a0, android.accounts.Account a1) {
        return null;
    }

    public android.os.Bundle getAccountCredentialsForCloning(android.accounts.AccountAuthenticatorResponse a0, android.accounts.Account a1) {
        return null;
    }

    public android.os.Bundle addAccountFromCredentials(android.accounts.AccountAuthenticatorResponse a0, android.accounts.Account a1, android.os.Bundle a2) {
        return null;
    }

    public android.os.Bundle startAddAccountSession(android.accounts.AccountAuthenticatorResponse a0, java.lang.String a1, java.lang.String a2, java.lang.String[] a3, android.os.Bundle a4) {
        return null;
    }

    public android.os.Bundle startUpdateCredentialsSession(android.accounts.AccountAuthenticatorResponse a0, android.accounts.Account a1, java.lang.String a2, android.os.Bundle a3) {
        return null;
    }

    public android.os.Bundle finishSession(android.accounts.AccountAuthenticatorResponse a0, java.lang.String a1, android.os.Bundle a2) {
        return null;
    }

    public android.os.Bundle isCredentialsUpdateSuggested(android.accounts.AccountAuthenticatorResponse a0, android.accounts.Account a1, java.lang.String a2) {
        return null;
    }
}
