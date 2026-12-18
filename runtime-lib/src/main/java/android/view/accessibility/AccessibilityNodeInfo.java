package android.view.accessibility;
import android.view.View;

import android.graphics.Rect;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.List;

/**
 * 无障碍节点信息（AOSP android.view.accessibility.AccessibilityNodeInfo；
 * §31.7 C 档 lib POJO——节点树字段态；采集归无障碍桥）。
 */
public class AccessibilityNodeInfo implements Parcelable {

    public static final int ACTION_FOCUS = 0x00000001;
    public static final int ACTION_CLEAR_FOCUS = 0x00000002;
    public static final int ACTION_SELECT = 0x00000004;
    public static final int ACTION_CLEAR_SELECTION = 0x00000008;
    public static final int ACTION_CLICK = 0x00000010;
    public static final int ACTION_LONG_CLICK = 0x00000020;
    public static final int ACTION_ACCESSIBILITY_FOCUS = 0x00000040;
    public static final int ACTION_CLEAR_ACCESSIBILITY_FOCUS = 0x00000080;
    public static final int ACTION_NEXT_AT_MOVEMENT_GRANULARITY = 0x00000100;
    public static final int ACTION_PREVIOUS_AT_MOVEMENT_GRANULARITY = 0x00000200;
    public static final int ACTION_NEXT_HTML_ELEMENT = 0x00000400;
    public static final int ACTION_PREVIOUS_HTML_ELEMENT = 0x00000800;
    public static final int ACTION_SCROLL_FORWARD = 0x00001000;
    public static final int ACTION_SCROLL_BACKWARD = 0x00002000;
    public static final int ACTION_COPY = 0x00004000;
    public static final int ACTION_PASTE = 0x00008000;
    public static final int ACTION_CUT = 0x00010000;
    public static final int ACTION_SET_SELECTION = 0x00020000;
    public static final int ACTION_EXPAND = 0x00040000;
    public static final int ACTION_COLLAPSE = 0x00080000;
    public static final int ACTION_DISMISS = 0x00100000;
    public static final int ACTION_SET_TEXT = 0x00200000;

    public static final int FOCUS_INPUT = 1;
    public static final int FOCUS_ACCESSIBILITY = 2;

    public static final class AccessibilityAction {
        private final int mId;
        private final CharSequence mLabel;

        // AOSP 标准动作实例（androidx AccessibilityActionCompat <clinit> sget 面）。
        public static final AccessibilityAction ACTION_FOCUS =
                new AccessibilityAction(0x00000001, null);
        public static final AccessibilityAction ACTION_CLEAR_FOCUS =
                new AccessibilityAction(0x00000002, null);
        public static final AccessibilityAction ACTION_SELECT =
                new AccessibilityAction(0x00000004, null);
        public static final AccessibilityAction ACTION_CLEAR_SELECTION =
                new AccessibilityAction(0x00000008, null);
        public static final AccessibilityAction ACTION_CLICK =
                new AccessibilityAction(0x00000010, null);
        public static final AccessibilityAction ACTION_LONG_CLICK =
                new AccessibilityAction(0x00000020, null);
        public static final AccessibilityAction ACTION_ACCESSIBILITY_FOCUS =
                new AccessibilityAction(0x00000040, null);
        public static final AccessibilityAction ACTION_CLEAR_ACCESSIBILITY_FOCUS =
                new AccessibilityAction(0x00000080, null);
        public static final AccessibilityAction ACTION_NEXT_AT_MOVEMENT_GRANULARITY =
                new AccessibilityAction(0x00000100, null);
        public static final AccessibilityAction ACTION_PREVIOUS_AT_MOVEMENT_GRANULARITY =
                new AccessibilityAction(0x00000200, null);
        public static final AccessibilityAction ACTION_NEXT_HTML_ELEMENT =
                new AccessibilityAction(0x00000400, null);
        public static final AccessibilityAction ACTION_PREVIOUS_HTML_ELEMENT =
                new AccessibilityAction(0x00000800, null);
        public static final AccessibilityAction ACTION_COPY =
                new AccessibilityAction(0x00004000, null);
        public static final AccessibilityAction ACTION_PASTE =
                new AccessibilityAction(0x00008000, null);
        public static final AccessibilityAction ACTION_CUT =
                new AccessibilityAction(0x00010000, null);
        public static final AccessibilityAction ACTION_SET_SELECTION =
                new AccessibilityAction(0x00020000, null);
        public static final AccessibilityAction ACTION_EXPAND =
                new AccessibilityAction(0x00040000, null);
        public static final AccessibilityAction ACTION_COLLAPSE =
                new AccessibilityAction(0x00080000, null);
        public static final AccessibilityAction ACTION_DISMISS =
                new AccessibilityAction(0x00100000, null);
        public static final AccessibilityAction ACTION_SCROLL_FORWARD =
                new AccessibilityAction(0x00001000, null);
        public static final AccessibilityAction ACTION_SCROLL_BACKWARD =
                new AccessibilityAction(0x00002000, null);
        public static final AccessibilityAction ACTION_SET_TEXT =
                new AccessibilityAction(0x00200000, null);
        public static final AccessibilityAction ACTION_SHOW_ON_SCREEN =
                new AccessibilityAction(0x01020006, null);
        public static final AccessibilityAction ACTION_SCROLL_TO_POSITION =
                new AccessibilityAction(0x01020007, null);
        public static final AccessibilityAction ACTION_SCROLL_UP =
                new AccessibilityAction(0x01020008, null);
        public static final AccessibilityAction ACTION_SCROLL_LEFT =
                new AccessibilityAction(0x01020009, null);
        public static final AccessibilityAction ACTION_SCROLL_DOWN =
                new AccessibilityAction(0x0102000a, null);
        public static final AccessibilityAction ACTION_SCROLL_RIGHT =
                new AccessibilityAction(0x0102000b, null);
        public static final AccessibilityAction ACTION_CONTEXT_CLICK =
                new AccessibilityAction(0x0102003c, null);
        public static final AccessibilityAction ACTION_SET_PROGRESS =
                new AccessibilityAction(0x0102003d, null);
        public static final AccessibilityAction ACTION_MOVE_WINDOW =
                new AccessibilityAction(0x01020042, null);
        public static final AccessibilityAction ACTION_SHOW_TOOLTIP =
                new AccessibilityAction(0x01020044, null);
        public static final AccessibilityAction ACTION_HIDE_TOOLTIP =
                new AccessibilityAction(0x01020045, null);
        public static final AccessibilityAction ACTION_PRESS_AND_HOLD =
                new AccessibilityAction(0x01020046, null);
        public static final AccessibilityAction ACTION_IME_ENTER =
                new AccessibilityAction(0x01020047, null);
        public static final AccessibilityAction ACTION_PAGE_UP =
                new AccessibilityAction(0x01020048, null);
        public static final AccessibilityAction ACTION_PAGE_DOWN =
                new AccessibilityAction(0x01020049, null);
        public static final AccessibilityAction ACTION_PAGE_LEFT =
                new AccessibilityAction(0x0102004a, null);
        public static final AccessibilityAction ACTION_PAGE_RIGHT =
                new AccessibilityAction(0x0102004b, null);
        public static final AccessibilityAction ACTION_DRAG_START =
                new AccessibilityAction(0x01020055, null);
        public static final AccessibilityAction ACTION_DRAG_ENTER =
                new AccessibilityAction(0x01020056, null);
        public static final AccessibilityAction ACTION_DRAG_EXIT =
                new AccessibilityAction(0x01020057, null);
        public static final AccessibilityAction ACTION_DRAG_END =
                new AccessibilityAction(0x01020058, null);
        public static final AccessibilityAction ACTION_DRAG_CANCEL =
                new AccessibilityAction(0x01020059, null);
        public static final AccessibilityAction ACTION_SHOW_TEXT_SUGGESTIONS =
                new AccessibilityAction(0x0102005a, null);
        public static final AccessibilityAction ACTION_DRAG_DROP =
                new AccessibilityAction(0x0102005b, null);

        public AccessibilityAction(int id, CharSequence label) {
            this.mId = id;
            this.mLabel = label;
        }

        public int getId() {
            return this.mId;
        }

        public CharSequence getLabel() {
            return this.mLabel;
        }

        @Override
        public String toString() {
            return "AccessibilityAction(id=" + this.mId + ")";
        }
    }

    int mWindowId = -1;
    long mSourceNodeId = -1;
    int mParentNodeId = -1;
    boolean mSealed;
    int mBoundsInParentSet;
    int mBoundsInScreenSet;
    boolean mEnabled = true;
    boolean mFocusable;
    boolean mFocused;
    boolean mSelected;
    boolean mClickable;
    boolean mLongClickable;
    boolean mContextClickable;
    boolean mCheckable;
    boolean mChecked;
    boolean mFocusableSet;
    boolean mFocusedSet;
    boolean mSelectedSet;
    boolean mClickableSet;
    boolean mLongClickableSet;
    boolean mContextClickableSet;
    boolean mCheckableSet;
    boolean mCheckedSet;
    boolean mPassword;
    boolean mScrollable;
    boolean mVisibleToUser;
    CharSequence mClassName;
    CharSequence mPackageName;
    CharSequence mText;
    CharSequence mContentDescription;
    CharSequence mError;
    int mMaxTextLength = -1;
    int mMovementGranularities;
    int mActions;
    final Rect mBoundsInParent = new Rect();
    final Rect mBoundsInScreen = new Rect();
    List<AccessibilityAction> mActionsList;
    Bundle mExtras;
    List<AccessibilityNodeInfo> mChildren;
    CollectionInfo mCollectionInfo;
    CollectionItemInfo mCollectionItemInfo;

    public AccessibilityNodeInfo() {
    }

    public AccessibilityNodeInfo(AccessibilityNodeInfo other) {
        copyFrom(other);
    }

    public static AccessibilityNodeInfo obtain(View source) {
        AccessibilityNodeInfo info = new AccessibilityNodeInfo();
        return info;
    }

    public static AccessibilityNodeInfo obtain(AccessibilityNodeInfo other) {
        return new AccessibilityNodeInfo(other);
    }

    public static AccessibilityNodeInfo obtain() {
        return new AccessibilityNodeInfo();
    }

    public void copyFrom(AccessibilityNodeInfo other) {
        if (other == null) return;
        this.mEnabled = other.mEnabled;
        this.mClassName = other.mClassName;
        this.mPackageName = other.mPackageName;
        this.mText = other.mText;
        this.mContentDescription = other.mContentDescription;
        this.mCollectionInfo = other.mCollectionInfo;
        this.mCollectionItemInfo = other.mCollectionItemInfo;
    }

    public void setSource(View source) {
    }

    public void setSource(View root, int virtualDescendantId) {
    }

    public AccessibilityNodeInfo findFocus(int focus) {
        return null;
    }

    public AccessibilityNodeInfo focusSearch(int direction) {
        return null;
    }

    public int getWindowId() {
        return this.mWindowId;
    }

    public int getChildCount() {
        return this.mChildren != null ? this.mChildren.size() : 0;
    }

    public AccessibilityNodeInfo getChild(int index) {
        return this.mChildren != null ? this.mChildren.get(index) : null;
    }

    public void addChild(View child) {
    }

    public void addChild(AccessibilityNodeInfo child) {
        if (this.mChildren == null) this.mChildren = new ArrayList<AccessibilityNodeInfo>();
        this.mChildren.add(child);
    }

    public void removeChild(View child) {
    }

    public void removeChild(AccessibilityNodeInfo child) {
        if (this.mChildren != null) this.mChildren.remove(child);
    }

    public AccessibilityNodeInfo getParent() {
        return null;
    }

    public void setParent(View parent) {
    }

    public void setParent(View root, int virtualDescendantId) {
    }

    public void setParent(AccessibilityNodeInfo parent) {
    }

    public void getBoundsInParent(Rect outBounds) {
        outBounds.set(this.mBoundsInParent);
    }

    public void setBoundsInParent(Rect bounds) {
        this.mBoundsInParent.set(bounds);
    }

    public void getBoundsInScreen(Rect outBounds) {
        outBounds.set(this.mBoundsInScreen);
    }

    public void setBoundsInScreen(Rect bounds) {
        this.mBoundsInScreen.set(bounds);
    }

    public boolean isVisibleToUser() {
        return this.mVisibleToUser;
    }

    public void setVisibleToUser(boolean visibleToUser) {
        this.mVisibleToUser = visibleToUser;
    }

    public CharSequence getPackageName() {
        return this.mPackageName;
    }

    public void setPackageName(CharSequence packageName) {
        this.mPackageName = packageName;
    }

    public CharSequence getClassName() {
        return this.mClassName;
    }

    public void setClassName(CharSequence className) {
        this.mClassName = className;
    }

    public CharSequence getText() {
        return this.mText;
    }

    public void setText(CharSequence text) {
        this.mText = text;
    }

    public CharSequence getContentDescription() {
        return this.mContentDescription;
    }

    public void setContentDescription(CharSequence contentDescription) {
        this.mContentDescription = contentDescription;
    }

    public CharSequence getError() {
        return this.mError;
    }

    public void setError(CharSequence error) {
        this.mError = error;
    }

    public int getMaxTextLength() {
        return this.mMaxTextLength;
    }

    public void setMaxTextLength(int max) {
        this.mMaxTextLength = max;
    }

    public boolean isEnabled() {
        return this.mEnabled;
    }

    public void setEnabled(boolean enabled) {
        this.mEnabled = enabled;
    }

    public boolean isCheckable() {
        return this.mCheckable;
    }

    public void setCheckable(boolean checkable) {
        this.mCheckable = checkable;
    }

    public boolean isChecked() {
        return this.mChecked;
    }

    public void setChecked(boolean checked) {
        this.mChecked = checked;
    }

    public boolean isFocusable() {
        return this.mFocusable;
    }

    public void setFocusable(boolean focusable) {
        this.mFocusable = focusable;
    }

    public boolean isFocused() {
        return this.mFocused;
    }

    public void setFocused(boolean focused) {
        this.mFocused = focused;
    }

    public boolean isSelected() {
        return this.mSelected;
    }

    public void setSelected(boolean selected) {
        this.mSelected = selected;
    }

    public boolean isClickable() {
        return this.mClickable;
    }

    public void setClickable(boolean clickable) {
        this.mClickable = clickable;
    }

    public boolean isLongClickable() {
        return this.mLongClickable;
    }

    public void setLongClickable(boolean longClickable) {
        this.mLongClickable = longClickable;
    }

    public boolean isContextClickable() {
        return this.mContextClickable;
    }

    public void setContextClickable(boolean contextClickable) {
        this.mContextClickable = contextClickable;
    }

    public boolean isPassword() {
        return this.mPassword;
    }

    public void setPassword(boolean password) {
        this.mPassword = password;
    }

    public boolean isScrollable() {
        return this.mScrollable;
    }

    public void setScrollable(boolean scrollable) {
        this.mScrollable = scrollable;
    }

    public void addAction(int action) {
        this.mActions |= action;
    }

    public void addAction(AccessibilityAction action) {
        if (this.mActionsList == null) this.mActionsList = new ArrayList<AccessibilityAction>();
        this.mActionsList.add(action);
    }

    public void removeAction(AccessibilityAction action) {
        if (this.mActionsList != null) this.mActionsList.remove(action);
    }

    public List<AccessibilityAction> getActionList() {
        return this.mActionsList != null ? this.mActionsList : new ArrayList<AccessibilityAction>();
    }

    public int getActions() {
        return this.mActions;
    }

    public void setMovementGranularities(int granularities) {
        this.mMovementGranularities = granularities;
    }

    public int getMovementGranularities() {
        return this.mMovementGranularities;
    }

    public boolean performAction(int action) {
        return false;
    }

    public List<Integer> findAccessibilityNodeInfosByText(String text) {
        return new ArrayList<Integer>();
    }

    public List<Integer> findAccessibilityNodeInfosByViewId(String viewId) {
        return new ArrayList<Integer>();
    }

    public Bundle getExtras() {
        if (this.mExtras == null) this.mExtras = new Bundle();
        return this.mExtras;
    }

    public void setCollectionInfo(CollectionInfo collectionInfo) {
        this.mCollectionInfo = collectionInfo;
    }

    public CollectionInfo getCollectionInfo() {
        return this.mCollectionInfo;
    }

    public void setCollectionItemInfo(CollectionItemInfo collectionItemInfo) {
        this.mCollectionItemInfo = collectionItemInfo;
    }

    public CollectionItemInfo getCollectionItemInfo() {
        return this.mCollectionItemInfo;
    }

    public void recycle() {
    }

    @Override
    public boolean equals(Object object) {
        return this == object;
    }

    @Override
    public int hashCode() {
        return System.identityHashCode(this);
    }

    @Override
    public String toString() {
        return "AccessibilityNodeInfo{" + this.mClassName + "}";
    }

    @Override
    public int describeContents() {
        return 0;
    }

    public static final class CollectionInfo {
        public static final int SELECTION_MODE_NONE = 0;
        public static final int SELECTION_MODE_SINGLE = 1;
        public static final int SELECTION_MODE_MULTIPLE = 2;

        private int mRowCount;
        private int mColumnCount;
        private boolean mHierarchical;
        private int mSelectionMode;

        public CollectionInfo(int rowCount, int columnCount, boolean hierarchical) {
            this(rowCount, columnCount, hierarchical, SELECTION_MODE_NONE);
        }

        public CollectionInfo(int rowCount, int columnCount, boolean hierarchical,
                              int selectionMode) {
            setRowCount(rowCount);
            setColumnCount(columnCount);
            setHierarchical(hierarchical);
            setSelectionMode(selectionMode);
        }

        public static CollectionInfo obtain(CollectionInfo other) {
            if (other == null) return null;
            return new CollectionInfo(other.mRowCount, other.mColumnCount,
                    other.mHierarchical, other.mSelectionMode);
        }

        public static CollectionInfo obtain(int rowCount, int columnCount,
                                            boolean hierarchical) {
            return new CollectionInfo(rowCount, columnCount, hierarchical);
        }

        public static CollectionInfo obtain(int rowCount, int columnCount,
                                            boolean hierarchical, int selectionMode) {
            return new CollectionInfo(rowCount, columnCount, hierarchical,
                    selectionMode);
        }

        public int getRowCount() {
            return mRowCount;
        }

        public void setRowCount(int rowCount) {
            if (rowCount < -1) throw new IllegalArgumentException("rowCount < -1");
            mRowCount = rowCount;
        }

        public int getColumnCount() {
            return mColumnCount;
        }

        public void setColumnCount(int columnCount) {
            if (columnCount < -1) {
                throw new IllegalArgumentException("columnCount < -1");
            }
            mColumnCount = columnCount;
        }

        public boolean isHierarchical() {
            return mHierarchical;
        }

        public void setHierarchical(boolean hierarchical) {
            mHierarchical = hierarchical;
        }

        public int getSelectionMode() {
            return mSelectionMode;
        }

        public void setSelectionMode(int selectionMode) {
            if (selectionMode != SELECTION_MODE_NONE
                    && selectionMode != SELECTION_MODE_SINGLE
                    && selectionMode != SELECTION_MODE_MULTIPLE) {
                throw new IllegalArgumentException("invalid selectionMode");
            }
            mSelectionMode = selectionMode;
        }
    }

    public static final class CollectionItemInfo {
        private int mRowIndex;
        private int mRowSpan;
        private int mColumnIndex;
        private int mColumnSpan;
        private boolean mHeading;
        private boolean mSelected;

        public CollectionItemInfo(int rowIndex, int rowSpan, int columnIndex,
                                  int columnSpan, boolean heading) {
            this(rowIndex, rowSpan, columnIndex, columnSpan, heading, false);
        }

        public CollectionItemInfo(int rowIndex, int rowSpan, int columnIndex,
                                  int columnSpan, boolean heading,
                                  boolean selected) {
            setRowIndex(rowIndex);
            setRowSpan(rowSpan);
            setColumnIndex(columnIndex);
            setColumnSpan(columnSpan);
            setHeading(heading);
            setSelected(selected);
        }

        public static CollectionItemInfo obtain(CollectionItemInfo other) {
            if (other == null) return null;
            return new CollectionItemInfo(other.mRowIndex, other.mRowSpan,
                    other.mColumnIndex, other.mColumnSpan, other.mHeading,
                    other.mSelected);
        }

        public static CollectionItemInfo obtain(int rowIndex, int rowSpan,
                                                int columnIndex, int columnSpan,
                                                boolean heading) {
            return new CollectionItemInfo(rowIndex, rowSpan, columnIndex,
                    columnSpan, heading);
        }

        public static CollectionItemInfo obtain(int rowIndex, int rowSpan,
                                                int columnIndex, int columnSpan,
                                                boolean heading, boolean selected) {
            return new CollectionItemInfo(rowIndex, rowSpan, columnIndex,
                    columnSpan, heading, selected);
        }

        public int getRowIndex() {
            return mRowIndex;
        }

        public void setRowIndex(int rowIndex) {
            if (rowIndex < 0) throw new IllegalArgumentException("rowIndex < 0");
            mRowIndex = rowIndex;
        }

        public int getRowSpan() {
            return mRowSpan;
        }

        public void setRowSpan(int rowSpan) {
            if (rowSpan < 1) throw new IllegalArgumentException("rowSpan < 1");
            mRowSpan = rowSpan;
        }

        public int getColumnIndex() {
            return mColumnIndex;
        }

        public void setColumnIndex(int columnIndex) {
            if (columnIndex < 0) {
                throw new IllegalArgumentException("columnIndex < 0");
            }
            mColumnIndex = columnIndex;
        }

        public int getColumnSpan() {
            return mColumnSpan;
        }

        public void setColumnSpan(int columnSpan) {
            if (columnSpan < 1) {
                throw new IllegalArgumentException("columnSpan < 1");
            }
            mColumnSpan = columnSpan;
        }

        public boolean isHeading() {
            return mHeading;
        }

        public void setHeading(boolean heading) {
            mHeading = heading;
        }

        public boolean isSelected() {
            return mSelected;
        }

        public void setSelected(boolean selected) {
            mSelected = selected;
        }
    }

    public static final class TouchDelegateInfo implements Parcelable {
        private final java.util.Map<android.graphics.Region, android.view.View> mTargetMap;

        public TouchDelegateInfo(java.util.Map<android.graphics.Region, android.view.View> targetMap,
                                 int accessibilityFocusedDelegateIndex) {
            mTargetMap = targetMap;
        }

        public int getTargetForRegion(android.graphics.Region region) {
            if (mTargetMap == null || region == null) return -1;
            int index = 0;
            for (android.graphics.Region candidate : mTargetMap.keySet()) {
                if (candidate.equals(region)) return index;
                index++;
            }
            return -1;
        }

        public android.graphics.Region getRegionAt(int index) {
            if (mTargetMap == null || index < 0 || index >= mTargetMap.size()) return null;
            int i = 0;
            for (android.graphics.Region region : mTargetMap.keySet()) {
                if (i++ == index) return region;
            }
            return null;
        }

        public int getTargetCount() { return mTargetMap == null ? 0 : mTargetMap.size(); }
        @Override public int describeContents() { return 0; }
        @Override public void writeToParcel(Parcel dest, int flags) {
            // mTargetMap 的 key/value（Region/View）均未实现 Parcelable，按空映射写出。
            dest.writeInt(0);
        }

        public static final Parcelable.Creator<TouchDelegateInfo> CREATOR =
                new Parcelable.Creator<TouchDelegateInfo>() {
                    @Override public TouchDelegateInfo createFromParcel(Parcel source) {
                        source.readInt(); // mTargetMap 占位
                        return new TouchDelegateInfo(null, -1);
                    }
                    @Override public TouchDelegateInfo[] newArray(int size) {
                        return new TouchDelegateInfo[size];
                    }
                };
    }

    @SuppressWarnings("unchecked")
    private void readFromParcel(Parcel parcel) {
        ClassLoader loader = AccessibilityNodeInfo.class.getClassLoader();
        mWindowId = parcel.readInt();
        mSourceNodeId = parcel.readLong();
        mParentNodeId = parcel.readInt();
        mSealed = parcel.readInt() != 0;
        mBoundsInParentSet = parcel.readInt();
        mBoundsInScreenSet = parcel.readInt();
        mEnabled = parcel.readInt() != 0;
        mFocusable = parcel.readInt() != 0;
        mFocused = parcel.readInt() != 0;
        mSelected = parcel.readInt() != 0;
        mClickable = parcel.readInt() != 0;
        mLongClickable = parcel.readInt() != 0;
        mContextClickable = parcel.readInt() != 0;
        mCheckable = parcel.readInt() != 0;
        mChecked = parcel.readInt() != 0;
        mFocusableSet = parcel.readInt() != 0;
        mFocusedSet = parcel.readInt() != 0;
        mSelectedSet = parcel.readInt() != 0;
        mClickableSet = parcel.readInt() != 0;
        mLongClickableSet = parcel.readInt() != 0;
        mContextClickableSet = parcel.readInt() != 0;
        mCheckableSet = parcel.readInt() != 0;
        mCheckedSet = parcel.readInt() != 0;
        mPassword = parcel.readInt() != 0;
        mScrollable = parcel.readInt() != 0;
        mVisibleToUser = parcel.readInt() != 0;
        mClassName = (CharSequence) parcel.readValue(loader);
        mPackageName = (CharSequence) parcel.readValue(loader);
        mText = (CharSequence) parcel.readValue(loader);
        mContentDescription = (CharSequence) parcel.readValue(loader);
        mError = (CharSequence) parcel.readValue(loader);
        mMaxTextLength = parcel.readInt();
        mMovementGranularities = parcel.readInt();
        mActions = parcel.readInt();
        readRect(parcel, mBoundsInParent);
        readRect(parcel, mBoundsInScreen);
        int actionCount = parcel.readInt();
        if (actionCount >= 0) {
            mActionsList = new ArrayList<AccessibilityAction>(actionCount);
            for (int i = 0; i < actionCount; i++) {
                int id = parcel.readInt();
                CharSequence label = (CharSequence) parcel.readValue(loader);
                mActionsList.add(id < 0 && label == null
                        ? null : new AccessibilityAction(id, label));
            }
        } else {
            mActionsList = null;
        }
        mExtras = parcel.readBundle(loader);
        int childCount = parcel.readInt();
        if (childCount >= 0) {
            mChildren = new ArrayList<AccessibilityNodeInfo>(childCount);
            for (int i = 0; i < childCount; i++) {
                mChildren.add(parcel.readInt() != 0
                        ? CREATOR.createFromParcel(parcel) : null);
            }
        } else {
            mChildren = null;
        }
        if (parcel.readInt() != 0) {
            mCollectionInfo = new CollectionInfo(
                    parcel.readInt(), parcel.readInt(),
                    parcel.readInt() != 0, parcel.readInt());
        } else {
            mCollectionInfo = null;
        }
        if (parcel.readInt() != 0) {
            mCollectionItemInfo = new CollectionItemInfo(
                    parcel.readInt(), parcel.readInt(), parcel.readInt(),
                    parcel.readInt(), parcel.readInt() != 0,
                    parcel.readInt() != 0);
        } else {
            mCollectionItemInfo = null;
        }
    }

    @Override
    public void writeToParcel(Parcel parcel, int flags) {
        parcel.writeInt(mWindowId);
        parcel.writeLong(mSourceNodeId);
        parcel.writeInt(mParentNodeId);
        parcel.writeInt(mSealed ? 1 : 0);
        parcel.writeInt(mBoundsInParentSet);
        parcel.writeInt(mBoundsInScreenSet);
        parcel.writeInt(mEnabled ? 1 : 0);
        parcel.writeInt(mFocusable ? 1 : 0);
        parcel.writeInt(mFocused ? 1 : 0);
        parcel.writeInt(mSelected ? 1 : 0);
        parcel.writeInt(mClickable ? 1 : 0);
        parcel.writeInt(mLongClickable ? 1 : 0);
        parcel.writeInt(mContextClickable ? 1 : 0);
        parcel.writeInt(mCheckable ? 1 : 0);
        parcel.writeInt(mChecked ? 1 : 0);
        parcel.writeInt(mFocusableSet ? 1 : 0);
        parcel.writeInt(mFocusedSet ? 1 : 0);
        parcel.writeInt(mSelectedSet ? 1 : 0);
        parcel.writeInt(mClickableSet ? 1 : 0);
        parcel.writeInt(mLongClickableSet ? 1 : 0);
        parcel.writeInt(mContextClickableSet ? 1 : 0);
        parcel.writeInt(mCheckableSet ? 1 : 0);
        parcel.writeInt(mCheckedSet ? 1 : 0);
        parcel.writeInt(mPassword ? 1 : 0);
        parcel.writeInt(mScrollable ? 1 : 0);
        parcel.writeInt(mVisibleToUser ? 1 : 0);
        parcel.writeValue(mClassName);
        parcel.writeValue(mPackageName);
        parcel.writeValue(mText);
        parcel.writeValue(mContentDescription);
        parcel.writeValue(mError);
        parcel.writeInt(mMaxTextLength);
        parcel.writeInt(mMovementGranularities);
        parcel.writeInt(mActions);
        writeRect(parcel, mBoundsInParent);
        writeRect(parcel, mBoundsInScreen);
        if (mActionsList == null) {
            parcel.writeInt(-1);
        } else {
            parcel.writeInt(mActionsList.size());
            for (AccessibilityAction action : mActionsList) {
                parcel.writeInt(action == null ? -1 : action.mId);
                parcel.writeValue(action == null ? null : action.mLabel);
            }
        }
        parcel.writeBundle(mExtras);
        if (mChildren == null) {
            parcel.writeInt(-1);
        } else {
            parcel.writeInt(mChildren.size());
            for (AccessibilityNodeInfo child : mChildren) {
                parcel.writeInt(child == null ? 0 : 1);
                if (child != null) {
                    child.writeToParcel(parcel, 0);
                }
            }
        }
        if (mCollectionInfo == null) {
            parcel.writeInt(0);
        } else {
            parcel.writeInt(1);
            parcel.writeInt(mCollectionInfo.mRowCount);
            parcel.writeInt(mCollectionInfo.mColumnCount);
            parcel.writeInt(mCollectionInfo.mHierarchical ? 1 : 0);
            parcel.writeInt(mCollectionInfo.mSelectionMode);
        }
        if (mCollectionItemInfo == null) {
            parcel.writeInt(0);
        } else {
            parcel.writeInt(1);
            parcel.writeInt(mCollectionItemInfo.mRowIndex);
            parcel.writeInt(mCollectionItemInfo.mRowSpan);
            parcel.writeInt(mCollectionItemInfo.mColumnIndex);
            parcel.writeInt(mCollectionItemInfo.mColumnSpan);
            parcel.writeInt(mCollectionItemInfo.mHeading ? 1 : 0);
            parcel.writeInt(mCollectionItemInfo.mSelected ? 1 : 0);
        }
    }

    private static void writeRect(Parcel parcel, Rect rect) {
        parcel.writeInt(rect.left);
        parcel.writeInt(rect.top);
        parcel.writeInt(rect.right);
        parcel.writeInt(rect.bottom);
    }

    private static void readRect(Parcel parcel, Rect rect) {
        rect.left = parcel.readInt();
        rect.top = parcel.readInt();
        rect.right = parcel.readInt();
        rect.bottom = parcel.readInt();
    }

    public static final Parcelable.Creator<AccessibilityNodeInfo> CREATOR =
            new Parcelable.Creator<AccessibilityNodeInfo>() {
                @Override
                public AccessibilityNodeInfo createFromParcel(Parcel parcel) {
                    AccessibilityNodeInfo info = new AccessibilityNodeInfo();
                    info.readFromParcel(parcel);
                    return info;
                }

                @Override
                public AccessibilityNodeInfo[] newArray(int size) {
                    return new AccessibilityNodeInfo[size];
                }
            };

    public final class ExtraRenderingInfo {


        public ExtraRenderingInfo() {
        }

        public android.util.Size getLayoutSize() {
            return null;
        }

        public float getTextSizeInPx() {
            return 0.0f;
        }

        public int getTextSizeUnit() {
            return 0;
        }
    }

    public final class RangeInfo {

        public static final int RANGE_TYPE_FLOAT = 1;
        public static final int RANGE_TYPE_INT = 0;
        public static final int RANGE_TYPE_PERCENT = 2;

        public RangeInfo(int a0, float a1, float a2, float a3) {
        }

        public static android.view.accessibility.AccessibilityNodeInfo.RangeInfo obtain(int a0, float a1, float a2, float a3) {
            return null;
        }

        public int getType() {
            return 0;
        }

        public float getMin() {
            return 0.0f;
        }

        public float getMax() {
            return 0.0f;
        }

        public float getCurrent() {
            return 0.0f;
        }
    }
}
