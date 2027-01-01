package android.view.autofill;

import android.view.View;

/**
 * Guest 侧 android.view.autofill.AutofillId（AOSP 公开面）。
 *
 * <p>View.getAutofillId() 在 AOSP 中返回与 View 实例绑定的非空标识；Compose
 * 等框架在 AndroidComposeView 初始化时要求它非空，这里按 View id + 实例身份
 * 生成稳定标识，同一 View 的 getAutofillId 结果由 View 字段缓存复用。
 */
public final class AutofillId implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    private final int mViewId;
    private final int mUniqueId;
    private final boolean mIsVirtual;

    public AutofillId() {
        this(0, 0, false);
    }

    private AutofillId(int viewId, int uniqueId, boolean isVirtual) {
        mViewId = viewId;
        mUniqueId = uniqueId;
        mIsVirtual = isVirtual;
    }

    public static android.view.autofill.AutofillId create(android.view.View view, int virtualId) {
        if (view == null) throw new NullPointerException("view");
        return new AutofillId(view.getId(), System.identityHashCode(view), virtualId != -1);
    }

    public int hashCode() {
        int result = mViewId * 31 + mUniqueId;
        return mIsVirtual ? result * 31 + 1 : result;
    }

    public boolean equals(java.lang.Object other) {
        if (this == other) return true;
        if (!(other instanceof AutofillId)) return false;
        AutofillId id = (AutofillId) other;
        return mViewId == id.mViewId && mUniqueId == id.mUniqueId
                && mIsVirtual == id.mIsVirtual;
    }

    public java.lang.String toString() {
        return "AutofillId[" + mViewId + "," + mUniqueId + (mIsVirtual ? ",virtual" : "") + "]";
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel out, int flags) {
    }
}
