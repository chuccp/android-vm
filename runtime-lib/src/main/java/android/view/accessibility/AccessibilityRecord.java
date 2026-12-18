package android.view.accessibility;

import android.os.Parcel;
import android.os.Parcelable;
import android.view.View;

/**
 * 无障碍记录（AOSP android.view.accessibility.AccessibilityRecord；§31.7 C 档 lib
 * POJO——记录字段态）。
 */
public class AccessibilityRecord implements Parcelable {

    boolean mSealed;
    int mSourceWindowId = -1;
    int mSourceNodeId = -1;
    int mSourceNodeVirtualDescendantId = -1;
    int mWindowId = -1;
    int mMaxScrollX;
    int mMaxScrollY;
    int mScrollX;
    int mScrollY;
    boolean mScrollXSet;
    boolean mScrollYSet;
    boolean mEnabled = true;
    boolean mPassword;
    boolean mFullScreen;
    boolean mScrollable;
    boolean mChecked;
    boolean mFocusable;
    boolean mFocused;
    boolean mSelected;
    boolean mClickable;
    boolean mLongClickable;
    boolean mContextClickable;
    boolean mEnabledSet;
    boolean mPasswordSet;
    boolean mFullScreenSet;
    boolean mScrollableSet;
    boolean mCheckedSet;
    boolean mFocusableSet;
    boolean mFocusedSet;
    boolean mSelectedSet;
    boolean mClickableSet;
    boolean mLongClickableSet;
    boolean mContextClickableSet;
    int mItemCount;
    int mCurrentItemIndex;
    CharSequence mClassName;
    CharSequence mPackageName;
    CharSequence mContentDescription;
    CharSequence mBeforeText;
    java.util.List<CharSequence> mText = new java.util.ArrayList<CharSequence>();
    android.os.Bundle mAdditionalData;

    public AccessibilityRecord() {
    }

    public AccessibilityRecord(AccessibilityRecord record) {
        init(record);
    }

    public void init(AccessibilityRecord record) {
        if (record == null) return;
        this.mEnabled = record.mEnabled;
        this.mPassword = record.mPassword;
        this.mFullScreen = record.mFullScreen;
        this.mScrollable = record.mScrollable;
        this.mChecked = record.mChecked;
        this.mFocusable = record.mFocusable;
        this.mFocused = record.mFocused;
        this.mSelected = record.mSelected;
        this.mClickable = record.mClickable;
        this.mClassName = record.mClassName;
        this.mPackageName = record.mPackageName;
        this.mContentDescription = record.mContentDescription;
    }

    public void setSource(View source) {
    }

    public void setSource(View root, int virtualDescendantId) {
    }

    public AccessibilityNodeInfo getSource() {
        return null;
    }

    public int getWindowId() {
        return this.mWindowId;
    }

    public boolean isChecked() {
        return this.mChecked;
    }

    public void setChecked(boolean isChecked) {
        this.mChecked = isChecked;
    }

    public boolean isEnabled() {
        return this.mEnabled;
    }

    public void setEnabled(boolean isEnabled) {
        this.mEnabled = isEnabled;
    }

    public boolean isPassword() {
        return this.mPassword;
    }

    public void setPassword(boolean isPassword) {
        this.mPassword = isPassword;
    }

    public boolean isFullScreen() {
        return this.mFullScreen;
    }

    public void setFullScreen(boolean isFullScreen) {
        this.mFullScreen = isFullScreen;
    }

    public boolean isScrollable() {
        return this.mScrollable;
    }

    public void setScrollable(boolean isScrollable) {
        this.mScrollable = isScrollable;
    }

    public int getItemCount() {
        return this.mItemCount;
    }

    public void setItemCount(int itemCount) {
        this.mItemCount = itemCount;
    }

    public int getCurrentItemIndex() {
        return this.mCurrentItemIndex;
    }

    public void setCurrentItemIndex(int currentItemIndex) {
        this.mCurrentItemIndex = currentItemIndex;
    }

    public int getScrollX() {
        return this.mScrollX;
    }

    public void setScrollX(int scrollX) {
        this.mScrollX = scrollX;
    }

    public int getScrollY() {
        return this.mScrollY;
    }

    public void setScrollY(int scrollY) {
        this.mScrollY = scrollY;
    }

    public int getMaxScrollX() {
        return this.mMaxScrollX;
    }

    public void setMaxScrollX(int maxScrollX) {
        this.mMaxScrollX = maxScrollX;
    }

    public int getMaxScrollY() {
        return this.mMaxScrollY;
    }

    public void setMaxScrollY(int maxScrollY) {
        this.mMaxScrollY = maxScrollY;
    }

    public int getAddedCount() {
        return 0;
    }

    public void setAddedCount(int addedCount) {
    }

    public int getRemovedCount() {
        return 0;
    }

    public void setRemovedCount(int removedCount) {
    }

    public CharSequence getClassName() {
        return this.mClassName;
    }

    public void setClassName(CharSequence className) {
        this.mClassName = className;
    }

    public CharSequence getPackageName() {
        return this.mPackageName;
    }

    public void setPackageName(CharSequence packageName) {
        this.mPackageName = packageName;
    }

    public CharSequence getText() {
        return null;
    }

    public void setText(CharSequence text) {
    }

    public CharSequence getBeforeText() {
        return this.mBeforeText;
    }

    public void setBeforeText(CharSequence beforeText) {
        this.mBeforeText = beforeText;
    }

    public CharSequence getContentDescription() {
        return this.mContentDescription;
    }

    public void setContentDescription(CharSequence contentDescription) {
        this.mContentDescription = contentDescription;
    }

    public android.os.Bundle getExtras() {
        return this.mAdditionalData;
    }

    public void recycle() {
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel parcel, int flags) {
        parcel.writeInt(mSealed ? 1 : 0);
        parcel.writeInt(mSourceWindowId);
        parcel.writeInt(mSourceNodeId);
        parcel.writeInt(mSourceNodeVirtualDescendantId);
        parcel.writeInt(mWindowId);
        parcel.writeInt(mMaxScrollX);
        parcel.writeInt(mMaxScrollY);
        parcel.writeInt(mScrollX);
        parcel.writeInt(mScrollY);
        parcel.writeInt(mScrollXSet ? 1 : 0);
        parcel.writeInt(mScrollYSet ? 1 : 0);
        parcel.writeInt(mEnabled ? 1 : 0);
        parcel.writeInt(mPassword ? 1 : 0);
        parcel.writeInt(mFullScreen ? 1 : 0);
        parcel.writeInt(mScrollable ? 1 : 0);
        parcel.writeInt(mChecked ? 1 : 0);
        parcel.writeInt(mFocusable ? 1 : 0);
        parcel.writeInt(mFocused ? 1 : 0);
        parcel.writeInt(mSelected ? 1 : 0);
        parcel.writeInt(mClickable ? 1 : 0);
        parcel.writeInt(mLongClickable ? 1 : 0);
        parcel.writeInt(mContextClickable ? 1 : 0);
        parcel.writeInt(mEnabledSet ? 1 : 0);
        parcel.writeInt(mPasswordSet ? 1 : 0);
        parcel.writeInt(mFullScreenSet ? 1 : 0);
        parcel.writeInt(mScrollableSet ? 1 : 0);
        parcel.writeInt(mCheckedSet ? 1 : 0);
        parcel.writeInt(mFocusableSet ? 1 : 0);
        parcel.writeInt(mFocusedSet ? 1 : 0);
        parcel.writeInt(mSelectedSet ? 1 : 0);
        parcel.writeInt(mClickableSet ? 1 : 0);
        parcel.writeInt(mLongClickableSet ? 1 : 0);
        parcel.writeInt(mContextClickableSet ? 1 : 0);
        parcel.writeInt(mItemCount);
        parcel.writeInt(mCurrentItemIndex);
        parcel.writeValue(mClassName);
        parcel.writeValue(mPackageName);
        parcel.writeValue(mContentDescription);
        parcel.writeValue(mBeforeText);
        parcel.writeValue(mText);
        parcel.writeBundle(mAdditionalData);
    }

    @SuppressWarnings("unchecked")
    void readFromParcel(Parcel parcel) {
        ClassLoader loader = AccessibilityRecord.class.getClassLoader();
        mSealed = parcel.readInt() != 0;
        mSourceWindowId = parcel.readInt();
        mSourceNodeId = parcel.readInt();
        mSourceNodeVirtualDescendantId = parcel.readInt();
        mWindowId = parcel.readInt();
        mMaxScrollX = parcel.readInt();
        mMaxScrollY = parcel.readInt();
        mScrollX = parcel.readInt();
        mScrollY = parcel.readInt();
        mScrollXSet = parcel.readInt() != 0;
        mScrollYSet = parcel.readInt() != 0;
        mEnabled = parcel.readInt() != 0;
        mPassword = parcel.readInt() != 0;
        mFullScreen = parcel.readInt() != 0;
        mScrollable = parcel.readInt() != 0;
        mChecked = parcel.readInt() != 0;
        mFocusable = parcel.readInt() != 0;
        mFocused = parcel.readInt() != 0;
        mSelected = parcel.readInt() != 0;
        mClickable = parcel.readInt() != 0;
        mLongClickable = parcel.readInt() != 0;
        mContextClickable = parcel.readInt() != 0;
        mEnabledSet = parcel.readInt() != 0;
        mPasswordSet = parcel.readInt() != 0;
        mFullScreenSet = parcel.readInt() != 0;
        mScrollableSet = parcel.readInt() != 0;
        mCheckedSet = parcel.readInt() != 0;
        mFocusableSet = parcel.readInt() != 0;
        mFocusedSet = parcel.readInt() != 0;
        mSelectedSet = parcel.readInt() != 0;
        mClickableSet = parcel.readInt() != 0;
        mLongClickableSet = parcel.readInt() != 0;
        mContextClickableSet = parcel.readInt() != 0;
        mItemCount = parcel.readInt();
        mCurrentItemIndex = parcel.readInt();
        mClassName = (CharSequence) parcel.readValue(loader);
        mPackageName = (CharSequence) parcel.readValue(loader);
        mContentDescription = (CharSequence) parcel.readValue(loader);
        mBeforeText = (CharSequence) parcel.readValue(loader);
        Object text = parcel.readValue(loader);
        if (text instanceof java.util.List) {
            mText = new java.util.ArrayList<CharSequence>();
            for (Object item : (java.util.List<?>) text) {
                mText.add((CharSequence) item);
            }
        } else {
            mText = new java.util.ArrayList<CharSequence>();
        }
        mAdditionalData = parcel.readBundle(loader);
    }

    public static final Parcelable.Creator<AccessibilityRecord> CREATOR =
            new Parcelable.Creator<AccessibilityRecord>() {
                @Override
                public AccessibilityRecord createFromParcel(Parcel parcel) {
                    AccessibilityRecord record = new AccessibilityRecord();
                    record.readFromParcel(parcel);
                    return record;
                }

                @Override
                public AccessibilityRecord[] newArray(int size) {
                    return new AccessibilityRecord[size];
                }
            };
}
