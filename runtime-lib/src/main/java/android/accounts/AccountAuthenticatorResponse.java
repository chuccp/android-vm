package android.accounts;

/**
 * Guest 侧 android.accounts.AccountAuthenticatorResponse（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AccountAuthenticatorResponse implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public AccountAuthenticatorResponse() {
    }

    public AccountAuthenticatorResponse(android.os.Parcel a0) {
    }

    public void onResult(android.os.Bundle a0) {
    }

    public void onRequestContinued() {
    }

    public void onError(int a0, java.lang.String a1) {
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
