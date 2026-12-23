package android.widget;

import java.util.ArrayList;
import java.util.List;

/**
 * Guest 侧 android.widget.TabHost 通用语义：
 * TabSpec 构建（indicator/content/tag）、addTab/clearAllTabs、TabWidget 子视图
 * 挂载以及 current tab 状态与 OnTabChangeListener 回调。
 */
public class TabHost extends android.widget.FrameLayout
        implements android.view.ViewTreeObserver.OnTouchModeChangeListener {
    private final List<TabSpec> mTabSpecs = new ArrayList<TabSpec>();
    private int mCurrentTab = -1;
    private String mCurrentTabTag;
    private OnTabChangeListener mOnTabChangedListener;
    // AOSP TabHost 语义：setup/addTab 时为每个 tab indicator 安装点击监听，
    // 触摸由 indicator（或其子 View）消费后走标准 View.performClick ->
    // TabHost 切换当前 tab 并通知 OnTabChangeListener。
    private final android.view.View.OnClickListener mTabClickListener =
            new android.view.View.OnClickListener() {
        @Override
        public void onClick(android.view.View view) {
            TabWidget widget = getTabWidget();
            if (widget == null) return;
            int count = widget.getTabCount();
            for (int i = 0; i < count; i++) {
                if (widget.getChildTabViewAt(i) == view) {
                    setCurrentTab(i);
                    return;
                }
            }
        }
    };

    public TabHost(android.content.Context a0) {
        super(a0);
    }

    public TabHost(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0);
    }

    public TabHost(android.content.Context a0, android.util.AttributeSet a1, int a2) {
        super(a0);
    }

    public TabHost(android.content.Context a0, android.util.AttributeSet a1, int a2, int a3) {
        super(a0);
    }

    public TabHost.TabSpec newTabSpec(java.lang.String tag) {
        return new TabSpec(tag == null ? "" : tag);
    }

    public void setup() {
    }

    public void setup(android.app.LocalActivityManager a0) {
    }

    public void onTouchModeChanged(boolean a0) {
    }

    public void addTab(android.widget.TabHost.TabSpec spec) {
        if (spec == null) throw new NullPointerException("spec == null");
        mTabSpecs.add(spec);
        TabWidget tabWidget = getTabWidget();
        if (tabWidget != null) {
            android.view.View indicator = spec.mIndicatorView;
            if (indicator == null) {
                TextView text = new TextView(getContext());
                if (spec.mLabel != null) text.setText(spec.mLabel);
                if (spec.mIcon != null) text.setBackgroundDrawable(spec.mIcon);
                indicator = text;
            }
            tabWidget.addView(indicator,
                    new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 1.0f));
            indicator.setFocusable(true);
            indicator.setOnClickListener(mTabClickListener);
        }
        if (spec.mContentFactory != null) {
            spec.mContent = spec.mContentFactory.createTabContent(spec.mTag);
        } else if (spec.mContentId != 0) {
            spec.mContent = findViewById(spec.mContentId);
        }
        if (mCurrentTab == -1) {
            setCurrentTab(0);
        } else {
            updateIndicatorVisibility();
        }
    }

    private void updateIndicatorVisibility() {
        TabWidget tabWidget = getTabWidget();
        if (tabWidget == null) return;
        for (int i = 0; i < mTabSpecs.size(); i++) {
            TabSpec spec = mTabSpecs.get(i);
            android.view.View indicator = tabWidget.getChildTabViewAt(i);
            if (indicator != null) {
                // AOSP TabHost.setCurrentTab：所有 tab 指示器保持可见，仅切换选中态。
                indicator.setSelected(i == mCurrentTab);
            }
            if (spec.mContent != null) {
                spec.mContent.setVisibility(i == mCurrentTab
                        ? android.view.View.VISIBLE : android.view.View.GONE);
            }
        }
    }

    public void clearAllTabs() {
        mTabSpecs.clear();
        mCurrentTab = -1;
        mCurrentTabTag = null;
        TabWidget tabWidget = getTabWidget();
        if (tabWidget != null) tabWidget.removeAllViews();
    }

    public android.widget.TabWidget getTabWidget() {
        return findTabWidget(this);
    }

    private static android.widget.TabWidget findTabWidget(android.view.ViewGroup group) {
        int count = group.getChildCount();
        for (int i = 0; i < count; i++) {
            android.view.View child = group.getChildAt(i);
            if (child instanceof android.widget.TabWidget) {
                return (android.widget.TabWidget) child;
            }
            if (child instanceof android.view.ViewGroup) {
                android.widget.TabWidget found = findTabWidget((android.view.ViewGroup) child);
                if (found != null) return found;
            }
        }
        return null;
    }

    public int getCurrentTab() {
        return mCurrentTab;
    }

    public java.lang.String getCurrentTabTag() {
        return mCurrentTabTag;
    }

    public android.view.View getCurrentTabView() {
        TabWidget tabWidget = getTabWidget();
        if (tabWidget == null || mCurrentTab < 0) return null;
        return tabWidget.getChildTabViewAt(mCurrentTab);
    }

    public android.view.View getCurrentView() {
        if (mCurrentTab < 0 || mCurrentTab >= mTabSpecs.size()) return null;
        return mTabSpecs.get(mCurrentTab).mContent;
    }

    public void setCurrentTabByTag(java.lang.String tag) {
        for (int i = 0; i < mTabSpecs.size(); i++) {
            if (mTabSpecs.get(i).mTag.equals(tag)) {
                setCurrentTab(i);
                return;
            }
        }
    }

    public android.widget.FrameLayout getTabContentView() {
        return null;
    }

    public boolean dispatchKeyEvent(android.view.KeyEvent a0) {
        return false;
    }

    public void dispatchWindowFocusChanged(boolean a0) {
    }

    public java.lang.CharSequence getAccessibilityClassName() {
        return null;
    }

    public void setCurrentTab(int index) {
        if (index < 0 || index >= mTabSpecs.size()) return;
        int old = mCurrentTab;
        mCurrentTab = index;
        mCurrentTabTag = mTabSpecs.get(index).mTag;
        android.util.Log.d("NestVmTab", "setCurrentTab old=" + old + " new=" + index
                + " tag=" + mCurrentTabTag + " listener=" + (mOnTabChangedListener == null ? "null" : mOnTabChangedListener.getClass().getName())
                + " content=" + (mTabSpecs.get(index).mContent == null ? "null" : mTabSpecs.get(index).mContent.getClass().getName()));
        updateIndicatorVisibility();
        if (old != index && mOnTabChangedListener != null) {
            mOnTabChangedListener.onTabChanged(mCurrentTabTag);
        }
        if (old != index) {
            postDelayed(new Runnable() {
                public void run() {
                    android.view.View rootV = TabHost.this.getRootView();
                    android.view.View c = rootV == null ? null : rootV.findViewById(0x7f0a1504);
                    android.util.Log.d("NestVmTree", "afterTab idx=" + mCurrentTab
                            + " rootKids=" + ((rootV instanceof android.view.ViewGroup) ? ((android.view.ViewGroup) rootV).getChildCount() : -1)
                            + " container=" + (c == null ? "null" : c.getClass().getName())
                            + " cls=" + TabHost.this.getClass().getName());
                    try {
                        for (java.lang.reflect.Field f : TabHost.this.getClass().getDeclaredFields()) {
                            if (f.getName().equals("mLastTab") || f.getName().equals("mAttached") || f.getName().equals("mPreTab") || f.getName().equals("mCurrentTab") || f.getName().equals("mContainerId")) {
                                f.setAccessible(true);
                                Object v = f.get(TabHost.this);
                                StringBuilder fs = new StringBuilder("tabField " + f.getName() + "=" + v);
                                if (v != null && !(v instanceof Number) && !(v instanceof Boolean)) {
                                    for (java.lang.reflect.Field g : v.getClass().getDeclaredFields()) {
                                        try { g.setAccessible(true); fs.append(" ").append(g.getName()).append("=").append(g.get(v)); } catch (Throwable ignore) {}
                                    }
                                }
                                android.util.Log.d("NestVmTree", fs.toString());
                            }
                        }
                    } catch (Throwable t) {
                        android.util.Log.d("NestVmTree", "reflect err=" + t);
                    }
                    if (c instanceof android.view.ViewGroup) {
                        android.view.ViewGroup cg = (android.view.ViewGroup) c;
                        for (int i = 0; i < cg.getChildCount(); i++) {
                            android.view.View ch = cg.getChildAt(i);
                            android.util.Log.d("NestVmTree", "child[" + i + "]=" + ch.getClass().getName()
                                    + " id=0x" + Integer.toHexString(ch.getId()) + " vis=" + ch.getVisibility()
                                    + " rect=" + ch.getLeft() + "," + ch.getTop() + " " + ch.getWidth() + "x" + ch.getHeight());
                        }
                        for (int ci = 0; ci < cg.getChildCount(); ci++) {
                            android.util.Log.d("NestVmTree", "=== subtree of child[" + ci + "]");
                            dumpViewTree(cg.getChildAt(ci), 0, new int[]{ci == cg.getChildCount() - 1 ? 40 : 18});
                        }
                        android.widget.TabWidget tw = getTabWidget();
                        if (tw != null) {
                            android.util.Log.d("NestVmTree", "=== TabWidget subtree");
                            dumpViewTree(tw, 0, new int[]{24});
                        }
                    }
                }
            }, 1200);
        }
    }

    private static void dumpViewTree(android.view.View v, int depth, int[] budget) {
        if (v == null || budget[0] <= 0 || depth > 14) return;
        budget[0]--;
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < depth; i++) sb.append('.');
        sb.append(v.getClass().getName());
        sb.append(" id=0x").append(Integer.toHexString(v.getId()));
        sb.append(" vis=").append(v.getVisibility()).append(' ')
          .append(v.getLeft()).append(',').append(v.getTop()).append(' ')
          .append(v.getWidth()).append('x').append(v.getHeight());
        if (v instanceof TextView) {
            CharSequence t = ((TextView) v).getText();
            if (t != null && t.length() > 0) sb.append(" text=").append(t.length() > 24 ? t.subSequence(0, 24) : t);
            sb.append(" ts=").append(((TextView) v).getTextSize()).append(" tc=0x").append(Integer.toHexString(((TextView) v).getCurrentTextColor()));
        }

        if (v instanceof android.view.ViewGroup) {
            android.view.ViewGroup g = (android.view.ViewGroup) v;
            sb.append(" kids=").append(g.getChildCount());
            android.util.Log.d("NestVmTree", sb.toString());
            for (int i = 0; i < g.getChildCount(); i++) {
                dumpViewTree(g.getChildAt(i), depth + 1, budget);
            }
        } else {
            android.util.Log.d("NestVmTree", sb.toString());
        }
    }

    public void setOnTabChangedListener(android.widget.TabHost.OnTabChangeListener a0) {
        mOnTabChangedListener = a0;
    }

    public interface OnTabChangeListener {
        void onTabChanged(java.lang.String tag);
    }

    public interface TabContentFactory {
        android.view.View createTabContent(java.lang.String tag);
    }

    public class TabSpec {
        final String mTag;
        android.view.View mIndicatorView;
        java.lang.CharSequence mLabel;
        android.graphics.drawable.Drawable mIcon;
        TabContentFactory mContentFactory;
        int mContentId;
        android.view.View mContent;

        TabSpec(java.lang.String tag) {
            mTag = tag;
        }

        public android.widget.TabHost.TabSpec setIndicator(java.lang.CharSequence label) {
            mLabel = label;
            return this;
        }

        public android.widget.TabHost.TabSpec setIndicator(java.lang.CharSequence label,
                                                           android.graphics.drawable.Drawable icon) {
            mLabel = label;
            mIcon = icon;
            return this;
        }

        public android.widget.TabHost.TabSpec setIndicator(android.view.View view) {
            mIndicatorView = view;
            return this;
        }

        public android.widget.TabHost.TabSpec setContent(int viewId) {
            mContentId = viewId;
            mContentFactory = null;
            return this;
        }

        public android.widget.TabHost.TabSpec setContent(android.widget.TabHost.TabContentFactory factory) {
            mContentFactory = factory;
            mContentId = 0;
            return this;
        }

        public android.widget.TabHost.TabSpec setContent(android.content.Intent intent) {
            return this;
        }

        public java.lang.String getTag() {
            return mTag;
        }
    }
}
