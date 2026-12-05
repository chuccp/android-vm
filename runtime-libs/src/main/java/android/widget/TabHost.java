package android.widget;

import android.content.Context;
import android.content.Intent;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;

import java.util.ArrayList;
import java.util.List;

/** Platform TabHost with tag lookup, indicators and content switching. */
public class TabHost extends FrameLayout {
    public interface TabContentFactory { View createTabContent(String tag); }
    public interface OnTabChangeListener { void onTabChanged(String tabId); }

    public class TabSpec {
        private final String mTag;
        private CharSequence mLabel;
        private Drawable mIcon;
        private View mIndicator;
        private View mContentView;
        private TabContentFactory mFactory;
        private Intent mIntent;
        private int mLayoutId = -1;

        TabSpec(String tag) { mTag = tag; }
        public String getTag() { return mTag; }
        public TabSpec setIndicator(View indicator) { mIndicator = indicator; return this; }
        public TabSpec setIndicator(CharSequence label) { mLabel = label; return this; }
        public TabSpec setIndicator(CharSequence label, Drawable icon) {
            mLabel = label;
            mIcon = icon;
            return this;
        }
        public TabSpec setContent(View view) { mContentView = view; return this; }
        public TabSpec setContent(TabContentFactory factory) { mFactory = factory; return this; }
        public TabSpec setContent(Intent intent) { mIntent = intent; return this; }
        public TabSpec setContent(int layoutId) { mLayoutId = layoutId; return this; }

        private View indicatorView() {
            if (mIndicator != null) return mIndicator;
            TextView text = new TextView(getContext());
            text.setText(mLabel == null ? mTag : mLabel);
            text.setGravity(android.view.Gravity.CENTER);
            text.setPadding(24, 16, 24, 16);
            if (mIcon != null) {
                mIcon.setBounds(0, 0, mIcon.getIntrinsicWidth(), mIcon.getIntrinsicHeight());
                text.setCompoundDrawables(mIcon, null, null, null);
            }
            return text;
        }

        private View contentView() {
            if (mContentView != null) return mContentView;
            if (mFactory != null) mContentView = mFactory.createTabContent(mTag);
            else if (mLayoutId != -1) {
                mContentView = LayoutInflater.from(getContext())
                        .inflate(mLayoutId, mTabContent, false);
            }
            if (mContentView == null) {
                TextView empty = new TextView(getContext());
                empty.setText(mLabel == null ? mTag : mLabel);
                mContentView = empty;
            }
            return mContentView;
        }
    }

    private final List<TabSpec> mTabSpecs = new ArrayList<>();
    private final List<View> mTabIndicators = new ArrayList<>();
    private TabWidget mTabWidget;
    private FrameLayout mTabContent;
    private int mCurrentTab = -1;
    private OnTabChangeListener mOnTabChangeListener;
    private String mCurrentTabTag;

    public TabHost(Context context) { this(context, null); }
    public TabHost(Context context, AttributeSet attrs) { this(context, attrs, 0); }
    public TabHost(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }
    public TabHost(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr);
        setup();
    }

    public void setup() {
        if (mTabWidget != null) return;
        mTabWidget = new TabWidget(getContext());
        mTabWidget.setId(android.R.id.tabs);
        mTabContent = new FrameLayout(getContext());
        mTabContent.setId(android.R.id.tabcontent);
        addView(mTabWidget, new LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        addView(mTabContent, new LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
    }

    public void setup(android.app.LocalActivityManager activityManager) { setup(); }

    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        setup();
        int width = r - l;
        int height = b - t;
        int tabHeight = 0;
        if (mTabWidget != null) {
            mTabWidget.measure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
            tabHeight = mTabWidget.getMeasuredHeight();
            mTabWidget.layout(0, 0, width, tabHeight);
        }
        if (mTabContent != null) mTabContent.layout(0, tabHeight, width, height);
    }

    public TabSpec newTabSpec(String tag) { return new TabSpec(tag); }

    public void addTab(TabSpec tabSpec) {
        setup();
        View indicator = tabSpec.indicatorView();
        final int index = mTabSpecs.size();
        indicator.setOnClickListener(new OnClickListener() {
            @Override public void onClick(View v) { setCurrentTab(index); }
        });
        mTabSpecs.add(tabSpec);
        mTabIndicators.add(indicator);
        mTabWidget.addView(indicator, new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        View content = tabSpec.contentView();
        content.setVisibility(GONE);
        mTabContent.addView(content, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        if (mCurrentTab < 0) setCurrentTab(0);
    }

    public void clearAllTabs() {
        setup();
        mTabSpecs.clear();
        mTabIndicators.clear();
        mTabWidget.removeAllViews();
        mTabContent.removeAllViews();
        mCurrentTab = -1;
        mCurrentTabTag = null;
    }

    public int getCurrentTab() { return mCurrentTab; }
    public String getCurrentTabTag() { return mCurrentTabTag; }
    public View getCurrentTabView() {
        return mCurrentTab >= 0 && mCurrentTab < mTabIndicators.size()
                ? mTabIndicators.get(mCurrentTab) : null;
    }
    public View getCurrentView() {
        return mCurrentTab >= 0 && mCurrentTab < mTabContent.getChildCount()
                ? mTabContent.getChildAt(mCurrentTab) : null;
    }
    public TabWidget getTabWidget() { setup(); return mTabWidget; }
    public FrameLayout getTabContentView() { setup(); return mTabContent; }

    public void setCurrentTab(int index) {
        if (index < 0 || index >= mTabSpecs.size() || index == mCurrentTab) return;
        if (mCurrentTab >= 0 && mCurrentTab < mTabContent.getChildCount()) {
            mTabContent.getChildAt(mCurrentTab).setVisibility(GONE);
        }
        mCurrentTab = index;
        mCurrentTabTag = mTabSpecs.get(index).getTag();
        mTabContent.getChildAt(index).setVisibility(VISIBLE);
        mTabWidget.setCurrentTab(index);
        if (mOnTabChangeListener != null) mOnTabChangeListener.onTabChanged(mCurrentTabTag);
    }

    public void setCurrentTabByTag(String tag) {
        for (int i = 0; i < mTabSpecs.size(); i++) {
            if (mTabSpecs.get(i).getTag().equals(tag)) {
                setCurrentTab(i);
                return;
            }
        }
    }

    public void setOnTabChangedListener(OnTabChangeListener listener) {
        mOnTabChangeListener = listener;
    }

    public boolean dispatchKeyEvent(KeyEvent event) { return super.dispatchKeyEvent(event); }
    public void dispatchWindowFocusChanged(boolean hasFocus) {
        super.dispatchWindowFocusChanged(hasFocus);
    }
    public CharSequence getAccessibilityClassName() { return TabHost.class.getName(); }
    public void onTouchModeChanged(boolean isInTouchMode) { }
}
