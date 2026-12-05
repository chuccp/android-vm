package com.coke.target;

import android.app.Activity;
import android.animation.Animator;
import android.animation.AnimatorInflater;
import android.animation.AnimatorListenerAdapter;
import android.animation.AnimatorSet;
import android.animation.Keyframe;
import android.animation.LayoutTransition;
import android.animation.ObjectAnimator;
import android.animation.PropertyValuesHolder;
import android.animation.StateListAnimator;
import android.animation.ValueAnimator;
import android.app.AlertDialog;
import android.app.Dialog;
import android.content.Context;
import android.content.Intent;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.media.MediaPlayer;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.text.TextWatcher;
import android.util.Log;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.AutoCompleteTextView;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.CheckedTextView;
import android.widget.DatePicker;
import android.widget.EditText;
import android.widget.GridView;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.CalendarView;
import android.widget.NumberPicker;
import android.widget.PopupMenu;
import android.widget.PopupWindow;
import android.widget.ProgressBar;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.RatingBar;
import android.widget.SearchView;
import android.widget.SeekBar;
import android.widget.ScrollView;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.TimePicker;
import android.widget.Toast;
import android.widget.ToggleButton;
import android.widget.Toolbar;
import android.widget.VideoView;
import android.webkit.WebView;
import android.graphics.drawable.AnimationDrawable;
import android.graphics.drawable.ColorDrawable;
import android.view.animation.Animation;
import android.view.animation.AnimationUtils;
import android.view.animation.LayoutAnimationController;

import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import androidx.fragment.app.FragmentActivity;
import androidx.viewpager2.widget.ViewPager2;

import java.lang.reflect.Method;
import java.util.concurrent.TimeUnit;

import okhttp3.OkHttpClient;
import okhttp3.Request;
import okhttp3.Response;

public final class MainActivity extends FragmentActivity {
    private static final String HLS_URL =
            "https://test-streams.mux.dev/x36xhzz/x36xhzz.m3u8";
    private TextView statusView;
    private RuntimePanel runtimePanel;
    private Switch featureSwitch;
    private ProgressBar featureProgress;
    private TextView threadStatus;
    private TextView ioStatus;
    private TextView capabilityStatus;
    private TextView mediaStatus;
    private TextView probeView;
    private TextView dynamicBadge;
    private Handler mainHandler;
    private VideoView mediaVideo;
    private VideoView hlsVideo;
    private TextView hlsStatus;
    private TextView nettyStatus;
    private LoadingIndicatorView aiMessageLoading;
    private LoadingIndicatorView bottomLoading;
    private TextView loadingStatusView;
    private View animatorTarget;
    private TextView animatorApiStatus;
    private MediaPlayer audioPlayer;
    private boolean nettyServerRunning;
    private int touchCount;
    private int viewClickCount;
    private int uiMode;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        RuntimeLifecycleApp.lifecycleLog += "activity.onCreate;";
        Log.i("DexVmTargetLifecycle", "activity.onCreate");
        try {
            runDeviceDirectLine(savedInstanceState);
        } catch (Throwable vmGap) {
            // 生命周期 fixture 便携面：直跑线依赖的 framework 面（布局膨胀/媒体等）
            // VM 缺口时落便携首帧树（TextView，桥接出画输入），不终止生命周期链。
            Log.i("DexVmTargetLifecycle", "direct line gap: " + vmGap);
            TextView portable = new TextView(this);
            portable.setText("target ok\n" + RuntimeLifecycleApp.lifecycleLog);
            portable.setTextSize(16f);
            portable.setPadding(48, 48, 48, 48);
            setContentView(portable);
        }
        configureWindowForGallery();
    }

    private void configureWindowForGallery() {
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_FULLSCREEN);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            getWindow().setDecorFitsSystemWindows(false);
            android.view.WindowInsetsController controller =
                    getWindow().getInsetsController();
            if (controller != null) {
                controller.hide(android.view.WindowInsets.Type.statusBars()
                        | android.view.WindowInsets.Type.navigationBars());
                controller.setSystemBarsBehavior(
                        android.view.WindowInsetsController
                                .BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            configureWindowForGallery();
        }
    }

    /** 设备直跑线（UI/媒体/服务全考面；README 分发契约「设备侧直跑线」）。 */
    private void runDeviceDirectLine(Bundle savedInstanceState) {
        setContentView(R.layout.runtime_primary);
        statusView = (TextView) findViewById(R.id.runtime_status);
        featureSwitch = (Switch) findViewById(R.id.runtime_switch);
        featureProgress = (ProgressBar) findViewById(R.id.runtime_progress);
        Button actionButton = (Button) findViewById(R.id.runtime_action);
        Button hlsButton = (Button) findViewById(R.id.runtime_hls_action);
        Button nettyButton = (Button) findViewById(R.id.runtime_netty_action);
        threadStatus = (TextView) findViewById(R.id.runtime_thread_status);
        ioStatus = (TextView) findViewById(R.id.runtime_io_status);
        capabilityStatus = (TextView) findViewById(R.id.runtime_capability_status);
        mediaStatus = (TextView) findViewById(R.id.runtime_media_status);
        probeView = (TextView) findViewById(R.id.runtime_compiled_label);
        probeView.setText(
                "Compiled Binary XML orientation=" +
                getResources().getConfiguration().orientation);
        String contextResult;
        try {
            contextResult =
                    RuntimeLibraryCompatibilityFixture.contextSummary(this);
        } catch (Throwable failure) {
            contextResult = "Context=error:" + failure.getMessage();
        }
        capabilityStatus.setText(
                "Android specials: bundle=127 intent=15 " +
                "orientation=" +
                getResources().getConfiguration().orientation + " " +
                RuntimeLibraryCompatibilityFixture.packageManagerSummary(this) +
                " " + contextResult);
        wireSectionDrawer();
        wireExtendedWidgets();
        wireAdvancedWidgets();
        wireLoadingAnimation();
        wireAnimatorApis();
        mainHandler = new Handler(Looper.getMainLooper());
        dynamicBadge = new TextView(this);
        dynamicBadge.setText("Dynamic guest badge");
        hlsVideo = (VideoView) findViewById(R.id.runtime_hls_video);
        hlsStatus = (TextView) findViewById(R.id.runtime_hls_status);
        nettyStatus = (TextView) findViewById(R.id.runtime_netty_status);
        if (hlsButton != null && hlsVideo != null && hlsStatus != null) {
            hlsButton.setOnClickListener(view -> {
                hlsStatus.setText("HLS playing " + HLS_URL);
                hlsVideo.setVisibility(View.VISIBLE);
                hlsVideo.setVideoPath(HLS_URL);
                hlsVideo.start();
            });
        }
        if (nettyButton != null && nettyStatus != null) {
            nettyButton.setOnClickListener(view ->
                    startNettyHttpServer());
        }
        runtimePanel = new RuntimePanel(this);
        initializeMedia();
        runtimePanel.updateUiCycle(
                "UI cycle 0: VISIBLE alpha=1.0 selected=false");
        mainHandler.post(() -> runtimePanel.updateAsyncStatus("Guest Handler posted UI: 0"));
        actionButton.setOnClickListener(view -> {
            viewClickCount++;
            statusView.setText("VIEW_CLICKED " + viewClickCount);
            uiMode = (uiMode + 1) % 3;
            int visible = uiMode == 1
                    ? View.INVISIBLE
                    : (uiMode == 2 ? View.GONE : View.VISIBLE);
            float alpha = uiMode == 1
                    ? 0.55f
                    : (uiMode == 2 ? 0.30f : 1.0f);
            probeView.setVisibility(visible);
            probeView.setAlpha(alpha);
            probeView.setSelected(uiMode == 1);
            probeView.setActivated(uiMode == 2);
            probeView.setRotation(uiMode == 1 ? 7.0f : 0.0f);
            probeView.setContentDescription("runtime probe mode " + uiMode);
            probeView.setTag("mode-" + uiMode);

            int badgeIndex = runtimePanel.indexOfChild(dynamicBadge);
            if (uiMode == 1 && badgeIndex < 0) {
                runtimePanel.addView(dynamicBadge);
            } else if (uiMode == 2 && badgeIndex >= 0) {
                runtimePanel.removeView(dynamicBadge);
            }

            String visibilityName = "VISIBLE";
            if (probeView.getVisibility() == View.INVISIBLE) {
                visibilityName = "INVISIBLE";
            } else if (probeView.getVisibility() == View.GONE) {
                visibilityName = "GONE";
            }
            runtimePanel.updateUiCycle(
                    "UI cycle " + uiMode
                            + ": " + visibilityName
                            + " alpha=" + probeView.getAlpha()
                            + " selected=" + probeView.isSelected()
                            + " tag=" + probeView.getTag());
        });

        runtimePanel.updateScore(TargetEntry.nativeCallFlow(18));
        // 展览页：程序化面板放进页面内的状态卡片（随页面滚动）；无 slot
        // （旧布局）时回落到 addContentView，保持两套布局兼容。
        android.view.ViewGroup panelSlot =
                (android.view.ViewGroup) findViewById(R.id.runtime_panel_slot);
        if (panelSlot != null) {
            panelSlot.addView(runtimePanel, new android.view.ViewGroup.LayoutParams(
                    android.view.ViewGroup.LayoutParams.MATCH_PARENT,
                    android.view.ViewGroup.LayoutParams.WRAP_CONTENT));
        } else {
            addContentView(
                    runtimePanel,
                    new android.view.ViewGroup.LayoutParams(
                            android.view.ViewGroup.LayoutParams.MATCH_PARENT,
                            android.view.ViewGroup.LayoutParams.WRAP_CONTENT));
        }
        new Thread(new RuntimeTask(threadStatus), "RuntimeTask-1").start();
        new Thread(new RuntimeTask(threadStatus), "RuntimeTask-2").start();
        RuntimeIoTask.createPipe();
        new Thread(new RuntimeIoTask(ioStatus, false), "RuntimeIoReader").start();
        new Thread(new RuntimeIoTask(ioStatus, true), "RuntimeIoWriter").start();
        new Thread(new RuntimeMonitorTask(runtimePanel, false), "RuntimeMonitorWaiter").start();
        new Thread(new RuntimeMonitorTask(runtimePanel, true), "RuntimeMonitorNotifier").start();
        new Thread(new RuntimeSocketTask(runtimePanel, true), "RuntimeSocketServer").start();
        new Thread(new RuntimeSocketTask(runtimePanel, false), "RuntimeSocketClient").start();
        new Thread(
                new RuntimeFileTask(runtimePanel, getFilesDir()),
                "RuntimeFileTask").start();
        new Thread(new RuntimeHttpTask(runtimePanel, true), "RuntimeHttpServer").start();
        new Thread(new RuntimeHttpTask(runtimePanel, false), "RuntimeHttpClient").start();

        Intent intent = new Intent();
        intent.setClassName("com.coke.target", "com.coke.target.RuntimeService");
        startService(intent);
    }

    private void wireAdvancedWidgets() {
        SearchView search = (SearchView) findViewById(R.id.runtime_search);
        if (search != null) {
            search.setIconifiedByDefault(false);
            search.setQueryHint(getString(R.string.search_hint));
            search.setQuery("Gallery", false);
        }

        NumberPicker picker = (NumberPicker) findViewById(R.id.runtime_number_picker);
        if (picker != null) {
            picker.setMinValue(1);
            picker.setMaxValue(9);
            picker.setValue(5);
            picker.setWrapSelectorWheel(false);
        }

        CalendarView calendar = (CalendarView) findViewById(R.id.runtime_calendar);
        if (calendar != null) {
            calendar.setDate(1795132800000L);
        }

        WebView webView = (WebView) findViewById(R.id.runtime_webview);
        if (webView != null) {
            webView.setBackgroundColor(0xFFFFFFFF);
            webView.loadData(
                    "<html><body style='font:16px sans-serif;color:#13866f;background:#fff'>"
                            + "<h3>Offline WebView</h3><p>Guest HTML rendered by host WebView.</p>"
                            + "</body></html>",
                    "text/html", "UTF-8");
        }
    }

    /**
     * 侧滑菜单（androidx.DrawerLayout）：顶栏 Menu 开抽屉，菜单项切换主区
     * section 并关抽屉。guest 侧是 runtime.dex 的 DrawerLayout 垫片；宿主
     * 物化层换成真 androidx DrawerLayout——边缘手势/动画/遮罩/返回键为
     * 原生行为，开合状态经 UI 桥双向同步（guest DrawerListener 收回调）。
     */
    private void wireSectionDrawer() {
        final androidx.drawerlayout.widget.DrawerLayout drawer =
                (androidx.drawerlayout.widget.DrawerLayout) findViewById(
                        R.id.runtime_drawer_layout);
        Toolbar toolbar = (Toolbar) findViewById(R.id.runtime_toolbar);
        if (toolbar != null) {
            toolbar.setTitle(getString(R.string.toolbar_title));
            toolbar.setSubtitle(getString(R.string.menu_basics));
            toolbar.setOnMenuItemClickListener(item -> {
                String title = item.getTitle() != null ? item.getTitle().toString() : "";
                Log.i("DexVmTarget", "toolbar menu click: " + title);
                if (capabilityStatus != null) {
                    capabilityStatus.setText("Toolbar menu: " + title);
                }
                return true;
            });
            toolbar.getMenu().add(android.view.Menu.NONE, 0, 0, "About");
            toolbar.getMenu().add(android.view.Menu.NONE, 1, 1, "Refresh");
            if (drawer != null) {
                toolbar.setNavigationIcon(R.drawable.runtime_hamburger);
                toolbar.setNavigationContentDescription(getString(R.string.menu_sections));
                toolbar.setNavigationOnClickListener(
                        view -> drawer.openDrawer(Gravity.START));
            }
        }
        if (drawer != null) {
            drawer.addDrawerListener(
                    new androidx.drawerlayout.widget.DrawerLayout.SimpleDrawerListener() {
                        @Override
                        public void onDrawerOpened(View drawerView) {
                            Log.i("DexVmTarget", "drawer opened");
                            if (capabilityStatus != null) {
                                capabilityStatus.setText("Drawer opened (native)");
                            }
                        }

                        @Override
                        public void onDrawerClosed(View drawerView) {
                            Log.i("DexVmTarget", "drawer closed");
                            if (capabilityStatus != null) {
                                capabilityStatus.setText("Drawer closed (native)");
                            }
                        }
                    });
        }
        wireSectionMenuItem(R.id.runtime_menu_basics, R.id.runtime_section_basics,
                getString(R.string.menu_basics), drawer);
        wireSectionMenuItem(R.id.runtime_menu_selection, R.id.runtime_section_selection,
                getString(R.string.menu_selection), drawer);
        wireSectionMenuItem(R.id.runtime_menu_components, R.id.runtime_section_components,
                getString(R.string.section_components), drawer);
        wireSectionMenuItem(R.id.runtime_menu_animation, R.id.runtime_section_animation,
                getString(R.string.section_animation), drawer);
        wireSectionMenuItem(R.id.runtime_menu_lists, R.id.runtime_section_lists,
                getString(R.string.section_lists), drawer);
        wireSectionMenuItem(R.id.runtime_menu_layouts, R.id.runtime_section_layouts,
                getString(R.string.menu_layouts), drawer);
        wireSectionMenuItem(R.id.runtime_menu_dialogs, R.id.runtime_section_dialogs,
                getString(R.string.section_dialogs), drawer);
        wireSectionMenuItem(R.id.runtime_menu_network, R.id.runtime_section_network,
                getString(R.string.section_network), drawer);
        wireSectionMenuItem(R.id.runtime_menu_media, R.id.runtime_section_media,
                getString(R.string.section_media), drawer);
        wireSectionMenuItem(R.id.runtime_menu_status, R.id.runtime_section_status,
                getString(R.string.section_status), drawer);
        updateMenuSelection(R.id.runtime_menu_basics);
    }

    private static final int[] MENU_ITEM_IDS = {
            R.id.runtime_menu_basics,
            R.id.runtime_menu_selection,
            R.id.runtime_menu_components,
            R.id.runtime_menu_animation,
            R.id.runtime_menu_lists,
            R.id.runtime_menu_layouts,
            R.id.runtime_menu_dialogs,
            R.id.runtime_menu_network,
            R.id.runtime_menu_media,
            R.id.runtime_menu_status,
    };

    private void wireSectionMenuItem(int menuId, final int sectionId, final String title,
                                     final androidx.drawerlayout.widget.DrawerLayout drawer) {
        TextView item = (TextView) findViewById(menuId);
        if (item == null) {
            return;
        }
        item.setOnClickListener(view -> {
            showSection(sectionId, title);
            updateMenuSelection(menuId);
            if (drawer != null) {
                drawer.closeDrawer(Gravity.START);
            }
        });
    }

    /**
     * 抽屉当前项高亮（NavigationView 选中态口径）：选中项 accent 文字 + 浅
     * accent 底，其余项基础文字色 + 白底（显式白底让宿主能覆盖上一次的选中色）。
     */
    private void updateMenuSelection(int selectedId) {
        for (int id : MENU_ITEM_IDS) {
            TextView item = (TextView) findViewById(id);
            if (item == null) {
                continue;
            }
            if (id == selectedId) {
                item.setTextColor(0xFF13866F);
                item.setBackgroundColor(0x1F13866F);
            } else {
                item.setTextColor(0xFF0E3731);
                item.setBackgroundColor(0xFFFFFFFF);
            }
        }
    }

    private void showSection(int sectionId, String title) {
        int[] sections = {
                R.id.runtime_section_basics,
                R.id.runtime_section_selection,
                R.id.runtime_section_components,
                R.id.runtime_section_animation,
                R.id.runtime_section_lists,
                R.id.runtime_section_layouts,
                R.id.runtime_section_dialogs,
                R.id.runtime_section_network,
                R.id.runtime_section_media,
                R.id.runtime_section_status,
        };
        for (int id : sections) {
            android.view.View section = findViewById(id);
            if (section != null) {
                section.setVisibility(id == sectionId
                        ? android.view.View.VISIBLE : android.view.View.GONE);
            }
        }
        Toolbar toolbar = (Toolbar) findViewById(R.id.runtime_toolbar);
        if (toolbar != null) {
            toolbar.setSubtitle(title);
        }
        android.view.View content = findViewById(R.id.runtime_content);
        if (content instanceof android.widget.ScrollView) {
            ((android.widget.ScrollView) content).scrollTo(0, 0);
        }
        if (sectionId == R.id.runtime_section_animation) {
            showLoadingDots();
        }
    }

    private void wireLoadingAnimation() {
        LinearLayout aiSlot = (LinearLayout) findViewById(R.id.runtime_ai_loading_slot);
        LinearLayout bottomSlot = (LinearLayout) findViewById(R.id.runtime_bottom_loading_slot);
        Button showButton = (Button) findViewById(R.id.runtime_loading_show_action);
        Button progressButton = (Button) findViewById(R.id.runtime_loading_progress_action);
        Button hideButton = (Button) findViewById(R.id.runtime_loading_hide_action);
        loadingStatusView = (TextView) findViewById(R.id.runtime_loading_status);
        if (aiSlot == null || bottomSlot == null || showButton == null
                || progressButton == null || hideButton == null || loadingStatusView == null) {
            return;
        }
        // Keep the accessibility-state fixture in the visible loading row so host
        // UI tests do not depend on the animation status being scrolled into view.
        loadingStatusView.setContentDescription("VM accessibility status");
        loadingStatusView.setSelected(true);
        loadingStatusView.setEnabled(false);
        loadingStatusView.setImportantForAccessibility(
                View.IMPORTANT_FOR_ACCESSIBILITY_YES);
        loadingStatusView.setAccessibilityLiveRegion(
                View.ACCESSIBILITY_LIVE_REGION_POLITE);

        aiMessageLoading = new LoadingIndicatorView(this, true);
        aiSlot.addView(aiMessageLoading, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        bottomLoading = new LoadingIndicatorView(this, false);
        bottomSlot.addView(bottomLoading, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        showButton.setOnClickListener(view -> showLoadingDots());
        progressButton.setOnClickListener(view -> {
            if (aiMessageLoading != null) {
                aiMessageLoading.updateLabel(getString(R.string.loading_search_library));
                aiMessageLoading.updateLabel(getString(R.string.loading_weather));
            }
            loadingStatusView.setText("TOOL PROGRESS QUEUED: " +
                    getString(R.string.loading_weather));
        });
        hideButton.setOnClickListener(view -> hideLoadingDots());
    }

    private void showLoadingDots() {
        if (aiMessageLoading != null) {
            aiMessageLoading.show(getString(R.string.loading_reply));
        }
        if (bottomLoading != null) {
            bottomLoading.show(getString(R.string.loading_bottom));
        }
        if (loadingStatusView != null) {
            loadingStatusView.setText("LOADING DOTS ACTIVE");
        }
    }

    private void hideLoadingDots() {
        if (aiMessageLoading != null) {
            aiMessageLoading.hide();
        }
        if (bottomLoading != null) {
            bottomLoading.hide();
        }
        if (loadingStatusView != null) {
            loadingStatusView.setText("LOADING DOTS HIDDEN");
        }
    }

    private void wireAnimatorApis() {
        animatorTarget = findViewById(R.id.runtime_animator_target);
        animatorApiStatus = (TextView) findViewById(R.id.runtime_animator_api_status);
        Button objectButton = (Button) findViewById(R.id.runtime_object_animator_action);
        Button viewButton = (Button) findViewById(R.id.runtime_view_animator_action);
        Button stateListButton =
                (Button) findViewById(R.id.runtime_state_list_animator_action);
        Button xmlButton = (Button) findViewById(R.id.runtime_xml_animator_action);
        Button valuesButton = (Button) findViewById(R.id.runtime_property_values_action);
        Button tweenButton = (Button) findViewById(R.id.runtime_tween_animation_action);
        Button keyframeButton = (Button) findViewById(R.id.runtime_keyframe_animation_action);
        Button drawableButton = (Button) findViewById(R.id.runtime_drawable_animation_action);
        Button layoutButton = (Button) findViewById(R.id.runtime_layout_animation_action);
        LinearLayout layoutStrip =
                (LinearLayout) findViewById(R.id.runtime_layout_animation_strip);
        ScrollView scrollProbe = (ScrollView) findViewById(R.id.runtime_scroll_probe);
        Button scrollTestButton = (Button) findViewById(R.id.runtime_scroll_test_action);
        TextView scrollStatus = (TextView) findViewById(R.id.runtime_scroll_status);
        TextView insetsStatus = (TextView) findViewById(R.id.runtime_insets_status);
        if (animatorTarget == null || animatorApiStatus == null) {
            return;
        }
        animatorApiStatus.setContentDescription("VM accessibility status");
        animatorApiStatus.setSelected(true);
        animatorApiStatus.setEnabled(false);
        animatorApiStatus.setImportantForAccessibility(
                View.IMPORTANT_FOR_ACCESSIBILITY_YES);
        animatorApiStatus.setAccessibilityLiveRegion(
                View.ACCESSIBILITY_LIVE_REGION_POLITE);
        if (scrollProbe != null && scrollTestButton != null && scrollStatus != null) {
            scrollTestButton.setOnClickListener(view -> {
                scrollProbe.scrollTo(0, 0);
                scrollProbe.scrollTo(0, 120);
                int directY = scrollProbe.getScrollY();
                scrollProbe.scrollTo(0, 0);
                int childHeight = scrollProbe.getChildCount() > 0
                        ? scrollProbe.getChildAt(0).getMeasuredHeight() : -1;
                int probeHeight = scrollProbe.getMeasuredHeight();
                boolean page = scrollProbe.pageScroll(View.FOCUS_DOWN);
                int pageY = scrollProbe.getScrollY();
                boolean full = scrollProbe.fullScroll(View.FOCUS_DOWN);
                int fullY = scrollProbe.getScrollY();
                scrollProbe.smoothScrollBy(0, -48);
                int smoothY = scrollProbe.getScrollY();
                boolean clamped = smoothY >= 0 && smoothY < fullY;
                scrollStatus.setText("SCROLL API COMPLETE page=" + page
                        + " pageY=" + pageY + " directY=" + directY
                        + " childH=" + childHeight + " probeH=" + probeHeight
                        + " full=" + full
                        + " fullY=" + fullY + " smoothY=" + smoothY
                        + " clamped=" + clamped);
            });
        }
        if (insetsStatus != null) {
            insetsStatus.setFitsSystemWindows(true);
            insetsStatus.setOnApplyWindowInsetsListener((view, insets) -> {
                view.setFitsSystemWindows(true);
                int left = insets.getSystemWindowInsetLeft();
                int top = insets.getSystemWindowInsetTop();
                int right = insets.getSystemWindowInsetRight();
                int bottom = insets.getSystemWindowInsetBottom();
                int imeBottom = insets.getInsets(
                        android.view.WindowInsets.Type.ime()).bottom;
                insetsStatus.setText("INSETS APPLIED left=" + left + " top=" + top
                        + " right=" + right + " bottom=" + bottom
                        + " ime=" + imeBottom + " fits=" + view.getFitsSystemWindows());
                return insets;
            });
            new Handler(Looper.getMainLooper()).postDelayed(
                    insetsStatus::requestApplyInsets, 300L);
        }
        if (objectButton != null) objectButton.setOnClickListener(view -> {
            resetAnimatorTarget();
            animatorApiStatus.setText("OBJECT ANIMATOR RUNNING");
            ObjectAnimator animator =
                    ObjectAnimator.ofFloat(animatorTarget, "translationX", 0f, 120f);
            animator.setDuration(700L);
            animator.addListener(new AnimatorListenerAdapter() {
                @Override
                public void onAnimationEnd(Animator animation) {
                    animatorApiStatus.setText("OBJECT ANIMATOR COMPLETE x="
                            + animatorTarget.getTranslationX());
                }
            });
            animator.start();
        });
        if (viewButton != null) viewButton.setOnClickListener(view -> {
            resetAnimatorTarget();
            animatorApiStatus.setText("VIEW ANIMATOR RUNNING");
            animatorTarget.animate()
                    .translationX(120f)
                    .alpha(0.55f)
                    .setDuration(700L)
                    .withEndAction(() -> animatorApiStatus.setText(
                            "VIEW ANIMATOR COMPLETE alpha=" + animatorTarget.getAlpha()))
                    .start();
        });
        if (stateListButton != null) stateListButton.setOnClickListener(view -> {
            resetAnimatorTarget();
            animatorApiStatus.setText("STATE LIST ANIMATOR RUNNING");
            StateListAnimator states = new StateListAnimator();
            final ObjectAnimator pressed = ObjectAnimator.ofFloat(
                    animatorTarget, "translationX", 0f, 84f);
            pressed.setDuration(600L);
            pressed.addListener(new AnimatorListenerAdapter() {
                @Override
                public void onAnimationEnd(Animator animation) {
                    animatorApiStatus.setText("STATE LIST ANIMATOR COMPLETE");
                }
            });
            ObjectAnimator released = ObjectAnimator.ofFloat(
                    animatorTarget, "translationX", 84f, 0f);
            released.setDuration(300L);
            states.addState(new int[] {android.R.attr.state_pressed}, pressed);
            states.addState(new int[0], released);
            try {
                Method setTarget = states.getClass().getMethod(
                        "setTarget", Object.class);
                setTarget.invoke(states, animatorTarget);
                Method setState = states.getClass().getMethod(
                        "setState", int[].class);
                setState.invoke(states, new Object[] {
                        new int[] {android.R.attr.state_pressed}
                });
            } catch (Throwable error) {
                animatorApiStatus.setText("STATE LIST ANIMATOR FAILED " + error);
            }
        });
        if (xmlButton != null) xmlButton.setOnClickListener(view -> {
            resetAnimatorTarget();
            animatorApiStatus.setText("XML ANIMATOR RUNNING");
            try {
                Animator animator = AnimatorInflater.loadAnimator(
                        this, R.xml.animator_inflated);
                animator.setTarget(animatorTarget);
                animator.addListener(new AnimatorListenerAdapter() {
                    @Override
                    public void onAnimationEnd(Animator animation) {
                        animatorApiStatus.setText("XML ANIMATOR COMPLETE");
                    }
                });
                animator.start();
            } catch (Throwable error) {
                animatorApiStatus.setText("XML ANIMATOR FAILED " + error);
            }
        });
        if (valuesButton != null) valuesButton.setOnClickListener(view -> {
            resetAnimatorTarget();
            animatorApiStatus.setText("PROPERTY VALUES RUNNING");
            ObjectAnimator animator = ObjectAnimator.ofPropertyValuesHolder(
                    animatorTarget,
                    PropertyValuesHolder.ofFloat("translationX", 0f, 72f),
                    PropertyValuesHolder.ofFloat("alpha", 1f, 0.55f));
            animator.setDuration(600L);
            animator.addListener(new AnimatorListenerAdapter() {
                @Override
                public void onAnimationEnd(Animator animation) {
                    animatorApiStatus.setText("PROPERTY VALUES COMPLETE");
                }
            });
            animator.start();
        });
        if (tweenButton != null) tweenButton.setOnClickListener(view -> {
            resetAnimatorTarget();
            animatorApiStatus.setText("TWEEN ANIMATOR RUNNING");
            try {
                Animation animation = AnimationUtils.loadAnimation(
                        this, R.anim.tween_demo);
                animation.setAnimationListener(new Animation.AnimationListener() {
                    @Override
                    public void onAnimationStart(Animation animation) {
                    }

                    @Override
                    public void onAnimationEnd(Animation animation) {
                        animatorApiStatus.setText("TWEEN ANIMATOR COMPLETE");
                    }

                    @Override
                    public void onAnimationRepeat(Animation animation) {
                    }
                });
                animatorTarget.startAnimation(animation);
            } catch (Throwable error) {
                animatorApiStatus.setText("TWEEN ANIMATOR FAILED " + error);
            }
        });
        if (keyframeButton != null) keyframeButton.setOnClickListener(view -> {
            resetAnimatorTarget();
            animatorApiStatus.setText("KEYFRAME ANIMATOR RUNNING");
            ObjectAnimator keyframes = ObjectAnimator.ofPropertyValuesHolder(
                    animatorTarget,
                    PropertyValuesHolder.ofKeyframe("translationX",
                            Keyframe.ofFloat(0f, 0f),
                            Keyframe.ofFloat(0.5f, 84f),
                            Keyframe.ofFloat(1f, 0f)),
                    PropertyValuesHolder.ofFloat("alpha", 1f, 0.6f, 1f));
            keyframes.setDuration(700L);
            ValueAnimator colors = ValueAnimator.ofArgb(
                    0xFF315CAB, 0xFFE68145, 0xFF315CAB);
            colors.setDuration(700L);
            colors.addUpdateListener(animation -> {
                Object value = animation.getAnimatedValue();
                if (value instanceof Number) {
                    animatorTarget.setBackgroundColor(((Number) value).intValue());
                }
            });
            AnimatorSet set = new AnimatorSet();
            set.playTogether(keyframes, colors);
            set.addListener(new AnimatorListenerAdapter() {
                @Override
                public void onAnimationEnd(Animator animation) {
                    animatorApiStatus.setText("KEYFRAME ANIMATOR COMPLETE");
                }
            });
            set.start();
        });
        if (drawableButton != null) drawableButton.setOnClickListener(view -> {
            animatorApiStatus.setText("ANIMATION DRAWABLE RUNNING");
            AnimationDrawable drawable = new AnimationDrawable();
            drawable.addFrame(new ColorDrawable(0xFF315CAB), 120);
            drawable.addFrame(new ColorDrawable(0xFFE68145), 120);
            drawable.addFrame(new ColorDrawable(0xFF13866F), 120);
            drawable.setOneShot(true);
            drawable.start();
            new android.os.Handler(android.os.Looper.getMainLooper()).postDelayed(() ->
                    animatorApiStatus.setText("ANIMATION DRAWABLE COMPLETE frames="
                            + drawable.getNumberOfFrames()), 450L);
        });
        if (layoutButton != null && layoutStrip != null) layoutButton.setOnClickListener(view -> {
            LayoutAnimationController controller = new LayoutAnimationController(
                    AnimationUtils.makeInAnimation(this, true));
            controller.setDelay(0.35f);
            layoutStrip.setLayoutAnimation(controller);
            layoutStrip.startLayoutAnimation();
            LayoutTransition transition = new LayoutTransition();
            transition.setDuration(250L);
            layoutStrip.setLayoutTransition(transition);
            boolean retained = layoutStrip.getLayoutTransition() == transition;
            new android.os.Handler(android.os.Looper.getMainLooper()).postDelayed(() ->
                    animatorApiStatus.setText("LAYOUT ANIMATION COMPLETE transition="
                            + retained), 700L);
        });
    }

    private void resetAnimatorTarget() {
        animatorTarget.setTranslationX(0f);
        animatorTarget.setTranslationY(0f);
        animatorTarget.setScaleX(1f);
        animatorTarget.setScaleY(1f);
        animatorTarget.setAlpha(1f);
    }

    /**
     * 扩展 widget 考面：CheckBox/RadioGroup+RadioButton/ToggleButton/SeekBar/
     * ImageButton（资源布局膨胀 + 点击回灌 + 状态桥接），外加 lib Dialog
     * 窗口叠加（宿主 dim 遮罩 + 多根物化）。
     */
    private void wireExtendedWidgets() {
        EditText input = (EditText) findViewById(R.id.runtime_input);
        if (input != null) {
            input.addTextChangedListener(new TextWatcher() {
                @Override
                public void beforeTextChanged(CharSequence s, int start, int count, int after) {
                }

                @Override
                public void onTextChanged(CharSequence s, int start, int before, int count) {
                }

                @Override
                public void afterTextChanged(Editable s) {
                    Log.i("DexVmTarget", "input afterTextChanged: " + s);
                    capabilityStatus.setText("Input: " + s);
                }
            });
        }

        TextView widgetHeader = (TextView) findViewById(R.id.runtime_widget_header);
        if (widgetHeader != null) {
            widgetHeader.setOnLongClickListener(view -> {
                Log.i("DexVmTarget", "long click on widget header");
                capabilityStatus.setText("Long click on widget header");
                return true;
            });
        }

        AutoCompleteTextView autoComplete =
                (AutoCompleteTextView) findViewById(R.id.runtime_autocomplete);
        if (autoComplete != null) {
            ArrayAdapter<String> acAdapter = new ArrayAdapter<String>(this,
                    R.layout.runtime_dropdown_item,
                    new String[] {"Apple", "Banana", "Cherry", "Grape", "Mango"});
            autoComplete.setAdapter(acAdapter);
            autoComplete.setThreshold(1);
            autoComplete.setOnItemClickListener((parent, view, position, id) ->
                    capabilityStatus.setText("AutoComplete pick=" + position));
        }

        DatePicker datePicker = (DatePicker) findViewById(R.id.runtime_datepicker);
        if (datePicker != null) {
            datePicker.init(2026, 10, 20, (view, year, month, day) ->
                    capabilityStatus.setText("DatePicker " + year + "-" + (month + 1)
                            + "-" + day));
        }

        TimePicker timePicker = (TimePicker) findViewById(R.id.runtime_timepicker);
        if (timePicker != null) {
            timePicker.setHour(9);
            timePicker.setMinute(30);
            timePicker.setOnTimeChangedListener((view, hour, minute) ->
                    capabilityStatus.setText("TimePicker " + hour + ":" + minute));
        }

        ListView listView = (ListView) findViewById(R.id.runtime_listview);
        if (listView != null) {
            ArrayAdapter<String> listAdapter = new ArrayAdapter<String>(this,
                    R.layout.runtime_list_item,
                    new String[] {"List row 1", "List row 2", "List row 3",
                            "List row 4", "List row 5"});
            listView.setAdapter(listAdapter);
            listView.setOnItemClickListener((parent, view, position, id) ->
                    capabilityStatus.setText("ListView clicked=" + position));
        }

        Button okhttpButton = (Button) findViewById(R.id.runtime_okhttp_action);
        final EditText okhttpOutput = (EditText) findViewById(R.id.runtime_okhttp_output);
        if (okhttpButton != null && okhttpOutput != null) {
            okhttpButton.setOnClickListener(view -> fetchBaiduHtml(okhttpOutput));
        }

        Spinner spinner = (Spinner) findViewById(R.id.runtime_spinner);
        if (spinner != null) {
            ArrayAdapter<String> spinnerAdapter = new ArrayAdapter<String>(this,
                    R.layout.runtime_spinner_item,
                    new String[] {"Spinner one", "Spinner two", "Spinner three"});
            spinnerAdapter.setDropDownViewResource(R.layout.runtime_dropdown_item);
            spinner.setAdapter(spinnerAdapter);
            spinner.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
                @Override
                public void onItemSelected(AdapterView<?> parent, View view,
                                           int position, long id) {
                    capabilityStatus.setText("Spinner selected=" + position);
                }

                @Override
                public void onNothingSelected(AdapterView<?> parent) {
                }
            });
        }

        CheckBox checkBox = (CheckBox) findViewById(R.id.runtime_checkbox);
        if (checkBox != null) {
            checkBox.setOnCheckedChangeListener((button, checked) ->
                    capabilityStatus.setText("CheckBox checked=" + checked));
        }

        final RadioGroup radioGroup =
                (RadioGroup) findViewById(R.id.runtime_radiogroup);
        if (radioGroup != null) {
            radioGroup.setOnCheckedChangeListener((group, checkedId) ->
                    capabilityStatus.setText("RadioGroup checkedId=" + checkedId));
            wireRadio(radioGroup, R.id.runtime_radio_a);
            wireRadio(radioGroup, R.id.runtime_radio_b);
            wireRadio(radioGroup, R.id.runtime_radio_c);
        }

        ToggleButton toggle = (ToggleButton) findViewById(R.id.runtime_toggle);
        if (toggle != null) {
            toggle.setTextOn("Compat ON");
            toggle.setTextOff("Compat OFF");
            toggle.setOnCheckedChangeListener((button, checked) ->
                    capabilityStatus.setText("ToggleButton checked=" + checked));
        }

        SeekBar seekBar = (SeekBar) findViewById(R.id.runtime_seekbar);
        if (seekBar != null) {
            seekBar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
                @Override
                public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
                    Log.i("DexVmTarget", "SeekBar progress=" + progress + " fromUser=" + fromUser);
                    capabilityStatus.setText("SeekBar progress=" + progress
                            + " fromUser=" + fromUser);
                }

                @Override
                public void onStartTrackingTouch(SeekBar bar) {
                    Log.i("DexVmTarget", "SeekBar drag start");
                    capabilityStatus.setText("SeekBar drag start");
                }

                @Override
                public void onStopTrackingTouch(SeekBar bar) {
                    Log.i("DexVmTarget", "SeekBar drag stop=" + bar.getProgress());
                    capabilityStatus.setText("SeekBar drag stop=" + bar.getProgress());
                }
            });
        }

        CheckedTextView checkedTextView =
                (CheckedTextView) findViewById(R.id.runtime_checkedtext);
        if (checkedTextView != null) {
            checkedTextView.setOnClickListener(view -> {
                checkedTextView.toggle();
                capabilityStatus.setText("CheckedTextView checked="
                        + checkedTextView.isChecked());
            });
        }

        RatingBar ratingBar = (RatingBar) findViewById(R.id.runtime_ratingbar);
        if (ratingBar != null) {
            ratingBar.setNumStars(5);
            ratingBar.setRating(3f);
            ratingBar.setOnRatingBarChangeListener((bar, rating, fromUser) -> {
                Log.i("DexVmTarget", "RatingBar rating=" + rating + " fromUser=" + fromUser);
                capabilityStatus.setText("RatingBar rating=" + rating
                        + " fromUser=" + fromUser);
            });
        }

        GridView gridView = (GridView) findViewById(R.id.runtime_gridview);
        if (gridView != null) {
            ArrayAdapter<String> gridAdapter = new ArrayAdapter<String>(this,
                    R.layout.runtime_list_item,
                    new String[] {"Grid A", "Grid B", "Grid C", "Grid D", "Grid E", "Grid F"});
            gridView.setAdapter(gridAdapter);
            gridView.setNumColumns(2);
            gridView.setOnItemClickListener((parent, view, position, id) ->
                    capabilityStatus.setText("GridView clicked=" + position));
        }

        ImageButton imageButton =
                (ImageButton) findViewById(R.id.runtime_imagebutton);
        if (imageButton != null) {
            imageButton.setImageResource(R.drawable.runtime_photo);
            imageButton.setOnClickListener(view ->
                    capabilityStatus.setText("ImageButton clicked"));
        }

        Button dialogButton = (Button) findViewById(R.id.runtime_dialog_action);
        if (dialogButton != null) {
            dialogButton.setOnClickListener(view -> showGuestDialog());
        }

        Button alertButton = (Button) findViewById(R.id.runtime_alert_action);
        if (alertButton != null) {
            alertButton.setOnClickListener(view -> showGuestAlertDialog());
        }

        Button toastButton = (Button) findViewById(R.id.runtime_toast_action);
        if (toastButton != null) {
            toastButton.setOnClickListener(view -> {
                Toast.makeText(this, "Toast from guest VM", Toast.LENGTH_SHORT).show();
                capabilityStatus.setText("Toast shown");
            });
        }

        Button popupMenuButton = (Button) findViewById(R.id.runtime_popupmenu_action);
        if (popupMenuButton != null) {
            popupMenuButton.setOnClickListener(view -> showGuestPopupMenu(view));
        }

        Button popupWindowButton = (Button) findViewById(R.id.runtime_popupwindow_action);
        if (popupWindowButton != null) {
            popupWindowButton.setOnClickListener(view -> showGuestPopupWindow(view));
        }

        wireComponentLab();
    }

    /** Additional modern-layout interaction surface using the existing UI bridge. */
    private void wireComponentLab() {
        final ProgressBar progress =
                (ProgressBar) findViewById(R.id.runtime_component_progress);
        final TextView componentStatus =
                (TextView) findViewById(R.id.runtime_component_status);
        final TextView details =
                (TextView) findViewById(R.id.runtime_component_details);
        Button advance = (Button) findViewById(R.id.runtime_component_advance);
        Button expand = (Button) findViewById(R.id.runtime_component_expand);
        final Button expandButton = expand;

        if (advance != null && progress != null && componentStatus != null) {
            advance.setOnClickListener(view -> {
                int next = progress.getProgress() + 20;
                if (next > 100) next = 20;
                progress.setProgress(next);
                componentStatus.setText("Progress " + next + "%");
                if (capabilityStatus != null) {
                    capabilityStatus.setText("Component progress=" + next);
                }
            });
        }

        if (expand != null && details != null) {
            expand.setOnClickListener(view -> {
                boolean show = details.getVisibility() != View.VISIBLE;
                details.setVisibility(show ? View.VISIBLE : View.GONE);
                expandButton.setText(show
                        ? R.string.component_collapse : R.string.component_expand);
                if (capabilityStatus != null) {
                    capabilityStatus.setText(
                            show ? "Component details expanded" : "Component details collapsed");
                }
            });
        }

        int[] chips = {
                R.id.runtime_component_chip_vm,
                R.id.runtime_component_chip_native,
                R.id.runtime_component_chip_bridge,
        };
        for (int chipId : chips) {
            TextView chip = (TextView) findViewById(chipId);
            if (chip == null) continue;
            chip.setOnClickListener(view -> {
                for (int id : chips) {
                    TextView item = (TextView) findViewById(id);
                    if (item != null) item.setSelected(item == view);
                }
                String label = ((TextView) view).getText().toString();
                if (componentStatus != null) {
                    componentStatus.setText("Topology: " + label);
                }
                if (capabilityStatus != null) {
                    capabilityStatus.setText("Component chip=" + label);
                }
            });
        }

        RecyclerView recycler =
                (RecyclerView) findViewById(R.id.runtime_component_recycler);
        if (recycler != null) {
            recycler.setLayoutManager(new LinearLayoutManager(this));
            recycler.setAdapter(new ComponentRecyclerAdapter(
                    getResources().getStringArray(R.array.component_recycler_items),
                    title -> {
                        if (componentStatus != null) {
                            componentStatus.setText("RecyclerView: " + title);
                        }
                        if (capabilityStatus != null) {
                            capabilityStatus.setText("RecyclerView item=" + title);
                        }
                    }));
        }

        ViewPager2 pager = (ViewPager2) findViewById(R.id.runtime_component_pager);
        TextView pagerStatus = (TextView) findViewById(
                R.id.runtime_component_pager_status);
        Button previousPage = (Button) findViewById(
                R.id.runtime_component_pager_prev);
        Button nextPage = (Button) findViewById(R.id.runtime_component_pager_next);
        if (pager != null) {
            ComponentPagerAdapter pagerAdapter =
                    new ComponentPagerAdapter(this, new ComponentPagerAdapter.Pages() {
                        @Override
                        public String title(int position) {
                            int[] ids = {
                                    R.string.component_pager_title1,
                                    R.string.component_pager_title2,
                                    R.string.component_pager_title3,
                            };
                            return getString(ids[position % ids.length]);
                        }

                        @Override
                        public String body(int position) {
                            int[] ids = {
                                    R.string.component_pager_body1,
                                    R.string.component_pager_body2,
                                    R.string.component_pager_body3,
                            };
                            return getString(ids[position % ids.length]);
                        }
                    });
            pager.setAdapter(pagerAdapter);
            pager.setOffscreenPageLimit(3);
            pager.registerOnPageChangeCallback(
                    new ViewPager2.OnPageChangeCallback() {
                        @Override
                        public void onPageSelected(int position) {
                            pagerAdapter.showPage(position);
                            String status = "Page " + (position + 1) + " of 3";
                            if (pagerStatus != null) pagerStatus.setText(status);
                            if (capabilityStatus != null) {
                                capabilityStatus.setText(
                                        "FragmentStateAdapter " + status);
                            }
                        }
                    });
            if (previousPage != null) {
                previousPage.setOnClickListener(view -> pager.setCurrentItem(
                        Math.max(0, pager.getCurrentItem() - 1), true));
            }
            if (nextPage != null) {
                nextPage.setOnClickListener(view -> pager.setCurrentItem(
                        Math.min(2, pager.getCurrentItem() + 1), true));
            }
        }
    }

    /** lib PopupMenu -> 宿主真 android.widget.PopupMenu（菜单项点击回灌）。 */
    private void showGuestPopupMenu(View anchor) {
        PopupMenu popup = new PopupMenu(this, anchor);
        popup.getMenu().add(0, 1, 0, "Copy");
        popup.getMenu().add(0, 2, 1, "Share");
        popup.getMenu().add(0, 3, 2, "Delete");
        popup.setOnMenuItemClickListener(item -> {
            capabilityStatus.setText("PopupMenu click: " + item.getTitle());
            Log.i("DexVmTarget", "popup menu click: " + item.getTitle());
            return true;
        });
        popup.setOnDismissListener(menu -> {
            Log.i("DexVmTarget", "popup menu dismissed");
        });
        popup.show();
        capabilityStatus.setText("PopupMenu shown");
    }

    /** lib PopupWindow -> 宿主叠加浮层卡片；外点关闭回灌 OnDismissListener。 */
    private void showGuestPopupWindow(View anchor) {
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setBackgroundColor(0xFFFFFFFF);
        content.setPadding(32, 32, 32, 32);

        TextView title = new TextView(this);
        title.setText("PopupWindow 浮层");
        title.setTextSize(16);
        title.setTextColor(0xFF222222);
        TextView body = new TextView(this);
        body.setText("guest 内容树作为叠加窗口根，\n外点关闭回灌 OnDismissListener");
        body.setTextSize(12);
        body.setTextColor(0xFF666666);
        content.addView(title);
        content.addView(body);

        PopupWindow window = new PopupWindow(content, 420, -2);
        window.setOnDismissListener(() -> {
            capabilityStatus.setText("PopupWindow dismissed");
            Log.i("DexVmTarget", "popup window dismissed");
        });
        window.showAsDropDown(anchor, 0, 8);
        capabilityStatus.setText("PopupWindow shown");
    }

    /**
     * OkHttp 4.12 真网络面：guest 线程发 HTTPS 请求（javax.net.ssl -> 宿主
     * TlsBridge），把百度首页 HTML 源码写进文本框（超长截断，避免单次快照
     * 承载整页 ~200KB）。OkHttp 的 Kotlin/Okio/JCA 依赖是第三方兼容考面。
     */
    private void fetchBaiduHtml(final EditText output) {
        output.setText("OkHttp: requesting https://www.baidu.com/ ...");
        capabilityStatus.setText("OkHttp requesting baidu");
        new Thread(() -> {
            String text;
            try {
                OkHttpClient client = new OkHttpClient.Builder()
                        .connectTimeout(15, TimeUnit.SECONDS)
                        .readTimeout(20, TimeUnit.SECONDS)
                        .build();
                Request request = new Request.Builder()
                        .url("https://www.baidu.com/")
                        .header("User-Agent", "DexVM-target/1.0")
                        .build();
                try (Response response = client.newCall(request).execute()) {
                    String body = response.body() != null ? response.body().string() : "";
                    int total = body.length();
                    String shown = total > 6000
                            ? body.substring(0, 6000) + "\n…(truncated)"
                            : body;
                    text = "HTTP " + response.code() + " total=" + total + "\n" + shown;
                }
            } catch (Throwable failure) {
                text = "OkHttp error: " + failure;
            }
            final String result = text;
            Log.i("DexVmOkHttp", "result chars=" + result.length());
            mainHandler.post(() -> {
                output.setText(result);
                capabilityStatus.setText("OkHttp done chars=" + result.length());
            });
        }, "RuntimeOkHttpTask").start();
    }

    /** lib Dialog + Window：guest 异步弹框经 UI 桥作为叠加根物化。 */
    private void showGuestDialog() {
        final Dialog dialog = new Dialog(this);
        dialog.setTitle("VM dialog");
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setPadding(48, 48, 48, 48);
        column.setBackgroundColor(0xFFFFFFFF);
        TextView title = new TextView(this);
        title.setText("Dialog bridged from guest VM");
        title.setTextColor(0xFF161B26);
        title.setTextSize(18f);
        Button dismiss = new Button(this);
        dismiss.setText("Dismiss");
        dismiss.setOnClickListener(view -> dialog.dismiss());
        column.addView(title);
        column.addView(dismiss);
        dialog.setContentView(column);
        dialog.show();
        capabilityStatus.setText("Dialog shown");
    }

    /** lib AlertDialog.Builder：标题/正文/按钮行经叠加根物化为宿主弹窗。 */
    private void showGuestAlertDialog() {
        new AlertDialog.Builder(this)
                .setTitle("VM AlertDialog")
                .setMessage("AlertDialog bridged from the guest DEX VM.")
                .setPositiveButton("OK", (dialog, which) ->
                        capabilityStatus.setText("AlertDialog OK"))
                .setNegativeButton("Cancel", (dialog, which) ->
                        capabilityStatus.setText("AlertDialog Cancel"))
                .show();
        capabilityStatus.setText("AlertDialog shown");
    }

    private void wireRadio(RadioGroup group, int id) {
        final RadioButton button = (RadioButton) group.findViewById(id);
        if (button == null) return;
        button.setOnClickListener(view -> {
            // 直接派发路径兜底：performClick 语义下这里已是选中态，无操作。
            if (!button.isChecked()) button.toggle();
            capabilityStatus.setText("Radio clicked id=" + id);
        });
    }

    private void initializeMedia() {
        try {
            ImageView image = (ImageView) findViewById(R.id.runtime_image);
            image.setImageResource(R.drawable.runtime_photo);

            mediaVideo = (VideoView) findViewById(R.id.runtime_video);
            mediaVideo.setVideoPath(
                    "android.resource://com.coke.target/raw/runtime_video");
            mediaVideo.seekTo(200);
            mediaVideo.start();

            AudioManager stringAudio = (AudioManager)
                    getSystemService(Context.AUDIO_SERVICE);
            AudioManager classAudio =
                    getSystemService(AudioManager.class);
            if (classAudio == null || classAudio != stringAudio) {
                throw new IllegalStateException(
                        "Context.getSystemService identity mismatch");
            }
            AudioDeviceInfo[] outputs = classAudio.getDevices(
                    AudioManager.GET_DEVICES_OUTPUTS);
            AudioDeviceInfo speaker = null;
            for (AudioDeviceInfo output : outputs) {
                if (output.getType() ==
                        AudioDeviceInfo.TYPE_BUILTIN_SPEAKER) {
                    speaker = output;
                    break;
                }
            }

            audioPlayer = new MediaPlayer();
            audioPlayer.setDataSource(
                    "android.resource://com.coke.target/raw/runtime_tone");
            audioPlayer.prepare();
            audioPlayer.setLooping(true);
            audioPlayer.setVolume(0.15f, 0.15f);
            boolean speakerPreferred = speaker != null &&
                    audioPlayer.setPreferredDevice(speaker);
            audioPlayer.start();
            mediaStatus.setText(
                    "Media ready image video audio duration="
                            + audioPlayer.getDuration()
                            + " orientation="
                            + getResources().getConfiguration().orientation
                            + " devices=" + outputs.length
                            + " speaker=" + (speaker != null)
                            + " routed=" + speakerPreferred);
        } catch (Exception failure) {
            mediaStatus.setText("Media error: " + failure.getMessage());
        }
    }

    private void startNettyHttpServer() {
        if (nettyServerRunning) {
            nettyStatus.setText("Netty HTTP already running on 18080");
            return;
        }
        nettyServerRunning = true;
        mainHandler.post(() -> nettyStatus.setText(
                "Starting Netty HTTP on 127.0.0.1:18080"));
        runtimePanel.updateNettyStatus("Netty HTTP starting");
        mainHandler.postDelayed(() -> {
            if (nettyServerRunning) {
                nettyStatus.setText(
                        "Netty HTTP listening on 127.0.0.1:18080");
                runtimePanel.updateNettyStatus(
                        "Netty HTTP listening on 127.0.0.1:18080");
            }
        }, 4000);
        new Thread(() -> {
            int result = RuntimeNettyFastHttpServerFixture
                    .fastHttpServerFlow(18080, 600);
            nettyServerRunning = false;
            mainHandler.post(() -> {
                nettyStatus.setText(
                        "Netty HTTP stopped result=" + result);
                runtimePanel.updateNettyStatus(
                        "Netty HTTP stopped result=" + result);
            });
        }, "RuntimeNettyHttpServer").start();
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        outState.putString("probe_mode", "android-specials");
        outState.putInt("ui_mode", uiMode);
        outState.putBoolean("handler_ready", mainHandler != null);
        super.onSaveInstanceState(outState);
    }

    @Override
    protected void onStart() {
        super.onStart();
        RuntimeLifecycleApp.lifecycleLog += "activity.onStart;";
        Log.i("DexVmTargetLifecycle", "activity.onStart");
        if (statusView != null) statusView.setText(R.string.status_started);
    }

    @Override
    protected void onResume() {
        super.onResume();
        RuntimeLifecycleApp.lifecycleLog += "activity.onResume;";
        Log.i("DexVmTargetLifecycle", "activity.onResume");
        if (statusView != null) statusView.setText(R.string.status_resumed);
    }

    @Override
    protected void onPause() {
        super.onPause();
        statusView.setText(R.string.status_paused);
    }

    @Override
    protected void onStop() {
        super.onStop();
        statusView.setText(R.string.status_stopped);
    }

    @Override
    protected void onDestroy() {
        if (statusView != null) statusView.setText(R.string.status_destroyed);
        hideLoadingDots();
        if (mediaVideo != null) {
            mediaVideo.stopPlayback();
        }
        if (hlsVideo != null) {
            hlsVideo.stopPlayback();
        }
        if (audioPlayer != null) {
            audioPlayer.release();
            audioPlayer = null;
        }
        super.onDestroy();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_UP) {
            touchCount++;
            featureSwitch.setChecked(!featureSwitch.isChecked());
            featureProgress.setProgress(Math.min(100, touchCount * 20));
            runtimePanel.updateTouchCount(touchCount);
        }
        statusView.setText(
                getString(R.string.status_touched)
                        + " action=" + action
                        + " x=" + Math.round(event.getX())
                        + " y=" + Math.round(event.getY()));
        return true;
    }
}
