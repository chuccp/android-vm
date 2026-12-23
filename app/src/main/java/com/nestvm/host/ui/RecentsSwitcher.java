package com.nestvm.host.ui;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewTreeObserver;
import android.view.animation.AccelerateInterpolator;
import android.view.animation.DecelerateInterpolator;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.catalog.ApkEntry;
import com.nestvm.host.runtime.AppTask;
import com.nestvm.host.runtime.AppTask.TaskState;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.function.BooleanSupplier;
import java.util.function.Supplier;

/**
 * 最近任务切换面板：仿 Android 官方最近任务的卡片轮播。
 *
 * <p>全屏半透明遮罩上横向排布任务卡片，当前聚焦卡片完整呈现，两侧卡片缩小/变淡
 * 形成折叠层次感。点按卡片切换任务；上滑卡片或点卡片右上角关闭按钮关闭任务；
 * 底部“全部关闭”一键收起所有任务；点右上角关闭按钮/返回键收起面板。</p>
 */
final class RecentsSwitcher {
    interface Listener {
        void onTaskChosen(AppTask task);

        void onCloseTask(AppTask task);

        void onCloseAll(List<AppTask> tasks);

        void onDismissed();
    }

    private static final int SCRIM_TOP = 0xF2111827;
    private static final int SCRIM_BOTTOM = 0xF6070C16;
    private static final float CARD_WIDTH_RATIO = 0.74f;
    private static final int MAX_CARD_WIDTH_DP = 420;
    private static final int CARD_GAP_DP = 10;

    private final Activity activity;
    private final FrameLayout parent;
    private final Listener listener;
    private final Supplier<List<AppTask>> tasksSupplier;
    private final Supplier<AppTask> activeSupplier;
    private final BooleanSupplier activeVisibleSupplier;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final int touchSlop;

    final FrameLayout overlay;
    private final HorizontalScrollView scroller;
    private final LinearLayout content;
    private final LinearLayout emptyState;
    private final LinearLayout bottomBar;
    private final TextView closeAllButton;

    private final List<CardHolder> cards = new ArrayList<>();
    private final Runnable refreshRunnable = new Runnable() {
        @Override
        public void run() {
            if (!showing) return;
            refreshTick();
            handler.postDelayed(this, 1000);
        }
    };
    private final Runnable snapRunnable = new Runnable() {
        @Override
        public void run() {
            if (!showing || touching || cards.isEmpty()) return;
            int scrollX = scroller.getScrollX();
            int idx = Math.round(scrollX / (float) Math.max(1, step));
            idx = Math.max(0, Math.min(cards.size() - 1, idx));
            focusedIndex = idx;
            int target = idx * step;
            if (Math.abs(scrollX - target) > 1) {
                scroller.smoothScrollTo(target, 0);
            }
            updateCardTransforms();
        }
    };

    private boolean showing;
    private boolean touching;
    private boolean pendingScroll;
    private int focusedIndex;
    private int cardWidth;
    private int cardGap;
    private int step;
    private String lastSignature = "";
    private Bitmap activePreview;
    private String activePreviewTaskPath;
    private ViewTreeObserver.OnPreDrawListener pendingPreDraw;

    RecentsSwitcher(Activity activity, FrameLayout parent, Listener listener,
                    Supplier<List<AppTask>> tasksSupplier,
                    Supplier<AppTask> activeSupplier,
                    BooleanSupplier activeVisibleSupplier) {
        this.activity = activity;
        this.parent = parent;
        this.listener = listener;
        this.tasksSupplier = tasksSupplier;
        this.activeSupplier = activeSupplier;
        this.activeVisibleSupplier = activeVisibleSupplier;
        this.touchSlop = ViewConfiguration.get(activity).getScaledTouchSlop();

        overlay = new FrameLayout(activity);
        overlay.setClickable(true);
        overlay.setFocusable(true);
        GradientDrawable scrim = new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM, new int[]{SCRIM_TOP, SCRIM_BOTTOM});
        overlay.setBackground(scrim);
        overlay.setElevation(dp(24));
        overlay.setVisibility(View.GONE);

        // 顶部：标题 + 关闭面板按钮
        LinearLayout topBar = new LinearLayout(activity);
        topBar.setOrientation(LinearLayout.HORIZONTAL);
        topBar.setGravity(Gravity.CENTER_VERTICAL);
        topBar.setPadding(dp(22), dp(14), dp(16), dp(6));
        TextView title = new TextView(activity);
        title.setText("最近任务");
        title.setTextColor(0xFFF5F8FF);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 19);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        topBar.addView(title, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        TextView closePanel = new TextView(activity);
        closePanel.setText("✕");
        closePanel.setTextColor(0xFFFFFFFF);
        closePanel.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        closePanel.setGravity(Gravity.CENTER);
        closePanel.setBackground(HostTheme.card(activity, 0x26FFFFFF, 18));
        closePanel.setContentDescription("关闭最近任务");
        closePanel.setOnClickListener(v -> dismiss());
        topBar.addView(closePanel, new LinearLayout.LayoutParams(dp(36), dp(36)));
        FrameLayout.LayoutParams topLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.WRAP_CONTENT);
        topLp.gravity = Gravity.TOP;
        overlay.addView(topBar, topLp);

        // 中部：横向卡片轮播
        scroller = new HorizontalScrollView(activity);
        scroller.setHorizontalScrollBarEnabled(false);
        scroller.setVerticalScrollBarEnabled(false);
        scroller.setClipToPadding(false);
        scroller.setFillViewport(false);
        scroller.setOverScrollMode(View.OVER_SCROLL_NEVER);
        content = new LinearLayout(activity);
        content.setOrientation(LinearLayout.HORIZONTAL);
        content.setGravity(Gravity.CENTER_VERTICAL);
        scroller.addView(content, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.MATCH_PARENT));
        scroller.setOnScrollChangeListener((v, scrollX, scrollY, oldScrollX, oldScrollY) -> {
            if (!showing) return;
            updateCardTransforms();
            if (!touching) scheduleSnap();
        });
        scroller.setOnTouchListener((v, event) -> {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    touching = true;
                    handler.removeCallbacks(snapRunnable);
                    break;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    touching = false;
                    scheduleSnap(180);
                    break;
                default:
                    break;
            }
            return false;
        });
        FrameLayout.LayoutParams scrollerLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT);
        scrollerLp.setMargins(0, dp(58), 0, dp(96));
        overlay.addView(scroller, scrollerLp);

        // 空状态
        emptyState = new LinearLayout(activity);
        emptyState.setOrientation(LinearLayout.VERTICAL);
        emptyState.setGravity(Gravity.CENTER_HORIZONTAL);
        TextView emptyGlyph = new TextView(activity);
        emptyGlyph.setText("▢");
        emptyGlyph.setTextColor(0x66FFFFFF);
        emptyGlyph.setTextSize(TypedValue.COMPLEX_UNIT_SP, 64);
        emptyGlyph.setGravity(Gravity.CENTER);
        emptyState.addView(emptyGlyph);
        TextView emptyTitle = new TextView(activity);
        emptyTitle.setText("没有应用在运行");
        emptyTitle.setTextColor(0xFFF1F5FD);
        emptyTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        emptyTitle.setTypeface(Typeface.DEFAULT_BOLD);
        emptyTitle.setGravity(Gravity.CENTER);
        emptyTitle.setPadding(0, dp(10), 0, 0);
        emptyState.addView(emptyTitle);
        TextView emptyHint = new TextView(activity);
        emptyHint.setText("从桌面打开应用后会显示在这里");
        emptyHint.setTextColor(0x99FFFFFF);
        emptyHint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        emptyHint.setGravity(Gravity.CENTER);
        emptyHint.setPadding(0, dp(8), 0, 0);
        emptyState.addView(emptyHint);
        emptyState.setVisibility(View.GONE);
        overlay.addView(emptyState, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.CENTER));

        // 底部：全部关闭 + 操作提示
        bottomBar = new LinearLayout(activity);
        bottomBar.setOrientation(LinearLayout.VERTICAL);
        bottomBar.setGravity(Gravity.CENTER_HORIZONTAL);
        closeAllButton = new TextView(activity);
        closeAllButton.setText("全部关闭");
        closeAllButton.setTextColor(0xFFF3F7FF);
        closeAllButton.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        closeAllButton.setTypeface(Typeface.DEFAULT_BOLD);
        closeAllButton.setGravity(Gravity.CENTER);
        closeAllButton.setPadding(dp(22), dp(9), dp(22), dp(9));
        closeAllButton.setBackground(HostTheme.card(activity, 0x2BFFFFFF, 22,
                0x33FFFFFF, 1f));
        closeAllButton.setContentDescription("全部关闭");
        closeAllButton.setOnClickListener(v -> closeAllAnimated());
        bottomBar.addView(closeAllButton);
        TextView hint = new TextView(activity);
        hint.setText("左右滑动切换 · 上滑卡片关闭");
        hint.setTextColor(0x8CFFFFFF);
        hint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        hint.setPadding(0, dp(8), 0, 0);
        bottomBar.addView(hint);
        FrameLayout.LayoutParams bottomLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT);
        bottomLp.gravity = Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL;
        bottomLp.bottomMargin = dp(14);
        overlay.addView(bottomBar, bottomLp);

        parent.addView(overlay, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));
    }

    boolean isShowing() {
        return showing;
    }

    void show(Bitmap preview, String previewTaskPath) {
        if (showing) return;
        showing = true;
        activePreview = preview;
        activePreviewTaskPath = previewTaskPath;
        focusedIndex = 0;
        lastSignature = "";
        overlay.bringToFront();
        overlay.setVisibility(View.VISIBLE);
        overlay.animate().cancel();
        overlay.setAlpha(0f);
        overlay.animate().alpha(1f).setDuration(180)
                .setInterpolator(new DecelerateInterpolator()).start();
        List<AppTask> tasks = tasksSupplier.get();
        AppTask active = activeSupplier.get();
        boolean activeVisible = activeVisibleSupplier.getAsBoolean();
        rebuild(tasks, active, activeVisible, false);
        handler.removeCallbacks(refreshRunnable);
        handler.postDelayed(refreshRunnable, 1000);
    }

    void dismiss() {
        if (!showing) return;
        showing = false;
        touching = false;
        handler.removeCallbacks(refreshRunnable);
        handler.removeCallbacks(snapRunnable);
        removePendingPreDraw();
        overlay.animate().cancel();
        overlay.animate().alpha(0f).setDuration(160)
                .setInterpolator(new AccelerateInterpolator(1.2f))
                .withEndAction(() -> {
                    if (showing) return;
                    overlay.setVisibility(View.GONE);
                    overlay.setAlpha(1f);
                    activePreview = null;
                    activePreviewTaskPath = null;
                    listener.onDismissed();
                }).start();
    }

    boolean handleBack() {
        if (!showing) return false;
        dismiss();
        return true;
    }

    void destroy() {
        showing = false;
        handler.removeCallbacks(refreshRunnable);
        handler.removeCallbacks(snapRunnable);
    }

    private void scheduleSnap() {
        scheduleSnap(150);
    }

    private void scheduleSnap(long delayMs) {
        handler.removeCallbacks(snapRunnable);
        handler.postDelayed(snapRunnable, delayMs);
    }

    private void refreshTick() {
        List<AppTask> tasks = tasksSupplier.get();
        AppTask active = activeSupplier.get();
        boolean activeVisible = activeVisibleSupplier.getAsBoolean();
        String signature = signature(tasks, active, activeVisible);
        if (!signature.equals(lastSignature)) {
            rebuild(tasks, active, activeVisible, true);
        } else {
            updateStats();
        }
    }

    private static String signature(List<AppTask> tasks, AppTask active, boolean activeVisible) {
        StringBuilder out = new StringBuilder();
        for (AppTask task : tasks) {
            out.append(task.apkPath()).append('#').append(task.state)
                    .append('#').append(task.processId).append('|');
        }
        out.append('@').append(active == null ? "" : active.apkPath())
                .append('#').append(activeVisible);
        return out.toString();
    }

    private void updateMetrics() {
        int width = parent.getWidth();
        if (width <= 0) width = activity.getResources().getDisplayMetrics().widthPixels;
        int gap = dp(CARD_GAP_DP);
        int widthLimit = dp(MAX_CARD_WIDTH_DP);
        int w = Math.min(Math.round(width * CARD_WIDTH_RATIO), widthLimit);
        w = Math.max(dp(200), w);
        cardWidth = w;
        cardGap = gap;
        step = cardWidth + cardGap;
        int pad = Math.max(0, (width - cardWidth - cardGap) / 2);
        content.setPadding(pad, dp(16), pad, dp(16));
    }

    private void rebuild(List<AppTask> tasks, AppTask active, boolean activeVisible,
                         boolean preserveFocus) {
        String focusPath = null;
        if (preserveFocus && focusedIndex >= 0 && focusedIndex < cards.size()) {
            focusPath = cards.get(focusedIndex).task.apkPath();
        } else if (preserveFocus && active != null) {
            focusPath = active.apkPath();
        }
        updateMetrics();
        removePendingPreDraw();
        content.removeAllViews();
        cards.clear();
        for (AppTask task : tasks) {
            CardHolder holder = buildCard(task, active, activeVisible);
            cards.add(holder);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                    cardWidth, LinearLayout.LayoutParams.MATCH_PARENT);
            lp.setMargins(cardGap / 2, 0, cardGap / 2, 0);
            content.addView(holder.card, lp);
        }
        lastSignature = signature(tasks, active, activeVisible);
        if (cards.isEmpty()) {
            focusedIndex = 0;
            emptyState.setVisibility(View.VISIBLE);
            bottomBar.setVisibility(View.GONE);
            return;
        }
        emptyState.setVisibility(View.GONE);
        bottomBar.setVisibility(View.VISIBLE);
        int idx = 0;
        if (focusPath != null) {
            for (int i = 0; i < cards.size(); i++) {
                if (cards.get(i).task.apkPath().equals(focusPath)) {
                    idx = i;
                    break;
                }
            }
        }
        focusedIndex = idx;
        pendingScroll = true;
        waitForPreDrawToScroll();
    }

    private void waitForPreDrawToScroll() {
        removePendingPreDraw();
        final ViewTreeObserver observer = overlay.getViewTreeObserver();
        pendingPreDraw = new ViewTreeObserver.OnPreDrawListener() {
            @Override
            public boolean onPreDraw() {
                if (!showing || cards.isEmpty()) {
                    removePendingPreDraw();
                    return true;
                }
                View card = cards.get(Math.max(0, Math.min(cards.size() - 1, focusedIndex))).card;
                if (card.getWidth() <= 0) return true;
                removePendingPreDraw();
                if (pendingScroll) {
                    pendingScroll = false;
                    scroller.scrollTo(focusedIndex * step, 0);
                }
                updateCardTransforms();
                return true;
            }
        };
        observer.addOnPreDrawListener(pendingPreDraw);
    }

    private void removePendingPreDraw() {
        if (pendingPreDraw == null) return;
        ViewTreeObserver observer = overlay.getViewTreeObserver();
        if (observer.isAlive()) observer.removeOnPreDrawListener(pendingPreDraw);
        pendingPreDraw = null;
    }

    private void updateCardTransforms() {
        if (cards.isEmpty()) return;
        float viewportCenter = scroller.getScrollX() + scroller.getWidth() / 2f;
        float span = Math.max(1f, step * 0.9f);
        for (CardHolder holder : cards) {
            if (holder.closing) continue;
            View card = holder.card;
            float cardCenter = card.getLeft() + card.getWidth() / 2f;
            float t = Math.min(1f, Math.abs(cardCenter - viewportCenter) / span);
            float scale = 1f - 0.12f * t;
            card.setScaleX(scale);
            card.setScaleY(scale);
            card.setAlpha(1f - 0.45f * t);
            card.setTranslationY(t * dp(8));
        }
    }

    private void updateStats() {
        for (CardHolder holder : cards) {
            holder.stats.setText(describeStats(holder.task));
        }
    }

    private void handleCardTap(CardHolder holder) {
        int index = cards.indexOf(holder);
        if (index < 0 || holder.closing) return;
        if (index != focusedIndex || Math.abs(scroller.getScrollX() - index * step) > 2) {
            focusedIndex = index;
            scroller.smoothScrollTo(index * step, 0);
            return;
        }
        chooseTask(holder);
    }

    private void chooseTask(CardHolder holder) {
        if (holder.closing) return;
        dismiss();
        listener.onTaskChosen(holder.task);
    }

    private void closeCardAnimated(CardHolder holder) {
        if (holder.closing || !showing) return;
        holder.closing = true;
        final View card = holder.card;
        card.animate().cancel();
        card.setPivotX(card.getWidth() / 2f);
        card.setPivotY(0f);
        float height = Math.max(1, card.getHeight());
        card.animate()
                .translationY(-height * 0.22f)
                .scaleX(0.86f)
                .scaleY(0.04f)
                .alpha(0f)
                .setDuration(240)
                .setInterpolator(new AccelerateInterpolator(1.8f))
                .withEndAction(() -> {
                    if (!showing) return;
                    listener.onCloseTask(holder.task);
                    content.removeView(card);
                    cards.remove(holder);
                    if (cards.isEmpty()) {
                        focusedIndex = 0;
                        lastSignature = "";
                        emptyState.setVisibility(View.VISIBLE);
                        bottomBar.setVisibility(View.GONE);
                        return;
                    }
                    focusedIndex = Math.max(0, Math.min(cards.size() - 1, focusedIndex));
                    pendingScroll = true;
                    waitForPreDrawToScroll();
                }).start();
    }

    private void closeAllAnimated() {
        if (!showing || cards.isEmpty()) return;
        List<AppTask> tasks = new ArrayList<>();
        for (CardHolder holder : cards) {
            if (!holder.closing) tasks.add(holder.task);
        }
        if (tasks.isEmpty()) return;
        closeAllButton.setEnabled(false);
        listener.onCloseAll(tasks);
        int delay = 0;
        for (CardHolder holder : cards) {
            if (holder.closing) continue;
            holder.closing = true;
            View card = holder.card;
            card.animate().cancel();
            card.setPivotX(card.getWidth() / 2f);
            card.setPivotY(0f);
            float height = Math.max(1, card.getHeight());
            card.animate()
                    .translationY(-height * 0.22f)
                    .scaleX(0.86f)
                    .scaleY(0.04f)
                    .alpha(0f)
                    .setStartDelay(delay)
                    .setDuration(220)
                    .setInterpolator(new AccelerateInterpolator(1.6f))
                    .start();
            delay += 45;
        }
        handler.postDelayed(this::dismiss, delay + 190);
    }

    // ---- 卡片视图 ----

    private CardHolder buildCard(AppTask task, AppTask active, boolean activeVisible) {
        final boolean isCurrent = task == active && activeVisible;
        String label = task.entry.label;
        if (label == null || label.isEmpty()) label = task.entry.apk.getName();

        CardHolder holder = new CardHolder(task, label);

        FrameLayout card = new FrameLayout(activity);
        card.setBackground(HostTheme.card(activity, 0xFFFFFFFF, 24, 0xFFDDE6F3, 1f));
        card.setElevation(dp(10));
        card.setClipToOutline(true);
        holder.card = card;

        LinearLayout column = new LinearLayout(activity);
        column.setOrientation(LinearLayout.VERTICAL);

        LinearLayout header = new LinearLayout(activity);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(dp(14), dp(12), dp(10), dp(10));
        FrameLayout iconBox = buildIcon(task.entry, 42);
        header.addView(iconBox, new LinearLayout.LayoutParams(dp(42), dp(42)));

        LinearLayout texts = new LinearLayout(activity);
        texts.setOrientation(LinearLayout.VERTICAL);
        texts.setPadding(dp(11), 0, dp(6), 0);
        TextView name = new TextView(activity);
        name.setText(label);
        name.setTextColor(HostTheme.TEXT);
        name.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        name.setTypeface(Typeface.DEFAULT_BOLD);
        name.setSingleLine(true);
        name.setEllipsize(TextUtils.TruncateAt.END);
        texts.addView(name);
        TextView stats = new TextView(activity);
        stats.setText(describeStats(task));
        stats.setTextColor(HostTheme.TEXT_SECONDARY);
        stats.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        stats.setSingleLine(true);
        stats.setEllipsize(TextUtils.TruncateAt.END);
        stats.setPadding(0, dp(3), 0, 0);
        texts.addView(stats);
        holder.stats = stats;
        header.addView(texts, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

        TextView close = new TextView(activity);
        close.setText("✕");
        close.setTextColor(0xFF5B6B82);
        close.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        close.setGravity(Gravity.CENTER);
        close.setBackground(HostTheme.card(activity, 0x121B2433, 15));
        close.setContentDescription("关闭 " + label);
        close.setOnClickListener(v -> closeCardAnimated(holder));
        header.addView(close, new LinearLayout.LayoutParams(dp(30), dp(30)));
        column.addView(header, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        View divider = new View(activity);
        divider.setBackgroundColor(0xFFE9EFF8);
        LinearLayout.LayoutParams dividerLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, Math.max(1, dp(0.75f)));
        dividerLp.setMargins(dp(16), 0, dp(16), 0);
        column.addView(divider, dividerLp);

        FrameLayout preview = new FrameLayout(activity);
        GradientDrawable previewBg = new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{0xFFF5F9FE, 0xFFE4EDFB});
        previewBg.setCornerRadius(dp(16));
        preview.setBackground(previewBg);
        preview.setClipToOutline(true);

        Bitmap bitmap = activePreviewTaskPath != null
                && activePreviewTaskPath.equals(task.apkPath()) ? activePreview : null;
        if (bitmap != null && !bitmap.isRecycled()) {
            ImageView image = new ImageView(activity);
            image.setScaleType(ImageView.ScaleType.CENTER_CROP);
            image.setImageBitmap(bitmap);
            preview.addView(image, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        } else {
            LinearLayout placeholder = new LinearLayout(activity);
            placeholder.setOrientation(LinearLayout.VERTICAL);
            placeholder.setGravity(Gravity.CENTER_HORIZONTAL);
            FrameLayout bigIcon = buildIcon(task.entry, 68);
            bigIcon.setElevation(dp(3));
            placeholder.addView(bigIcon, new LinearLayout.LayoutParams(dp(68), dp(68)));
            TextView placeholderName = new TextView(activity);
            placeholderName.setText(label);
            placeholderName.setTextColor(0xFF23364F);
            placeholderName.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
            placeholderName.setTypeface(Typeface.DEFAULT_BOLD);
            placeholderName.setGravity(Gravity.CENTER);
            placeholderName.setSingleLine(true);
            placeholderName.setEllipsize(TextUtils.TruncateAt.END);
            LinearLayout.LayoutParams pNameLp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT);
            pNameLp.topMargin = dp(14);
            placeholder.addView(placeholderName, pNameLp);
            TextView status = new TextView(activity);
            status.setText(describeStatus(task, isCurrent));
            status.setTextColor(HostTheme.TEXT_SECONDARY);
            status.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
            status.setGravity(Gravity.CENTER);
            LinearLayout.LayoutParams statusLp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT);
            statusLp.topMargin = dp(6);
            placeholder.addView(status, statusLp);
            holder.statusText = status;
            preview.addView(placeholder, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.CENTER));
        }

        TextView chip = new TextView(activity);
        chip.setText("当前");
        chip.setTextColor(0xFFFFFFFF);
        chip.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        chip.setTypeface(Typeface.DEFAULT_BOLD);
        chip.setBackground(HostTheme.card(activity, 0xFF315CAB, 10));
        chip.setPadding(dp(9), dp(4), dp(9), dp(4));
        chip.setVisibility(isCurrent ? View.VISIBLE : View.GONE);
        FrameLayout.LayoutParams chipLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.START);
        chipLp.setMargins(dp(10), dp(10), 0, 0);
        preview.addView(chip, chipLp);
        holder.currentChip = chip;

        LinearLayout.LayoutParams previewLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f);
        previewLp.setMargins(dp(10), 0, dp(10), dp(10));
        column.addView(preview, previewLp);

        card.addView(column, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));
        attachCardTouch(holder);
        return holder;
    }

    private void attachCardTouch(CardHolder holder) {
        final View card = holder.card;
        card.setOnTouchListener(new View.OnTouchListener() {
            private float downRawX;
            private float downRawY;
            private boolean dragging;

            @Override
            public boolean onTouch(View v, MotionEvent event) {
                switch (event.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        downRawX = event.getRawX();
                        downRawY = event.getRawY();
                        dragging = false;
                        return true;
                    case MotionEvent.ACTION_MOVE: {
                        float dx = event.getRawX() - downRawX;
                        float dy = event.getRawY() - downRawY;
                        if (!dragging && dy < -touchSlop && Math.abs(dy) > Math.abs(dx)) {
                            dragging = true;
                            scroller.requestDisallowInterceptTouchEvent(true);
                        }
                        if (dragging) {
                            card.setTranslationY(dy);
                            float height = Math.max(1f, card.getHeight());
                            float progress = Math.min(1f, -dy / (height * 0.55f));
                            card.setAlpha(1f - progress * 0.75f);
                            card.setScaleX(1f - progress * 0.08f);
                            card.setScaleY(1f - progress * 0.05f);
                        }
                        return true;
                    }
                    case MotionEvent.ACTION_UP: {
                        float dy = event.getRawY() - downRawY;
                        if (dragging) {
                            dragging = false;
                            scroller.requestDisallowInterceptTouchEvent(false);
                            float threshold = Math.min(dp(72),
                                    Math.max(1, card.getHeight()) * 0.16f);
                            if (-dy > threshold) {
                                closeCardAnimated(holder);
                            } else {
                                card.setScaleX(1f);
                                card.setScaleY(1f);
                                card.setAlpha(1f);
                                card.animate().translationY(0f).setDuration(160)
                                        .withEndAction(RecentsSwitcher.this::updateCardTransforms)
                                        .start();
                            }
                        } else {
                            handleCardTap(holder);
                        }
                        return true;
                    }
                    case MotionEvent.ACTION_CANCEL: {
                        if (dragging) {
                            dragging = false;
                            scroller.requestDisallowInterceptTouchEvent(false);
                            card.setScaleX(1f);
                            card.setScaleY(1f);
                            card.setAlpha(1f);
                            card.animate().translationY(0f).setDuration(140)
                                    .withEndAction(RecentsSwitcher.this::updateCardTransforms)
                                    .start();
                        }
                        return true;
                    }
                    default:
                        return false;
                }
            }
        });
    }

    private static String describeStatus(AppTask task, boolean isCurrent) {
        if (isCurrent) return "当前前台 · 点按返回";
        if (task.state == TaskState.STARTING) return "启动中…";
        if (task.state == TaskState.STOPPING) return "正在关闭…";
        return "后台运行中 · 点按切换";
    }

    private static String describeStats(AppTask task) {
        int processId = task.processId;
        if (processId <= 0) return "内存 — · CPU —";
        long[] stats = null;
        try {
            stats = NativeBridge.nativeGetAppProcessStats(processId);
        } catch (Throwable ignored) {
        }
        if (stats == null || stats.length < 4 || stats[0] != 1) {
            return "内存 — · CPU —";
        }
        long used = stats[1];
        long capacity = stats[2];
        long deciPercent = stats[3];
        StringBuilder out = new StringBuilder("内存 ");
        out.append(formatBytes(used));
        if (capacity > 0) {
            out.append(" / ").append(formatBytes(capacity));
        }
        out.append(" · CPU ");
        double percent = deciPercent / 10.0;
        if (percent >= 100.0) {
            out.append(String.format(Locale.US, "%.0f%%", percent));
        } else {
            out.append(String.format(Locale.US, "%.1f%%", percent));
        }
        return out.toString();
    }

    private static String formatBytes(long bytes) {
        if (bytes < 1024) return bytes + " B";
        if (bytes < 1024L * 1024L) {
            return String.format(Locale.US, "%.0f KB", bytes / 1024.0);
        }
        double mb = bytes / (1024.0 * 1024.0);
        if (mb >= 100.0) return String.format(Locale.US, "%.0f MB", mb);
        return String.format(Locale.US, "%.1f MB", mb);
    }

    private FrameLayout buildIcon(ApkEntry app, int sizeDp) {
        FrameLayout box = new FrameLayout(activity);
        box.setBackground(HostTheme.card(activity, 0xFFF1F4F9, sizeDp * 0.3f));
        Drawable icon = app.icon;
        if (icon != null) {
            ImageView image = new ImageView(activity);
            image.setImageDrawable(icon);
            int padding = dp(Math.max(4, sizeDp / 6f));
            image.setPadding(padding, padding, padding, padding);
            box.addView(image, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        } else {
            String label = app.label == null || app.label.isEmpty()
                    ? app.apk.getName() : app.label;
            TextView glyph = new TextView(activity);
            glyph.setText(label.substring(0, 1).toUpperCase(Locale.getDefault()));
            glyph.setTextColor(HostTheme.ACCENT);
            glyph.setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeDp * 0.42f);
            glyph.setTypeface(Typeface.DEFAULT_BOLD);
            glyph.setGravity(Gravity.CENTER);
            box.addView(glyph, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        }
        return box;
    }

    private int dp(float value) {
        return HostTheme.dp(activity, value);
    }

    private static final class CardHolder {
        final AppTask task;
        final String label;
        FrameLayout card;
        TextView stats;
        TextView statusText;
        TextView currentChip;
        boolean closing;

        CardHolder(AppTask task, String label) {
            this.task = task;
            this.label = label;
        }
    }
}