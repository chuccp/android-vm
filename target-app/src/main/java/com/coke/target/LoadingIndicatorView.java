package com.coke.target;

import android.content.Context;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Reusable dots-plus-label loading indicator with a minimum label dwell time.
 */
final class LoadingIndicatorView extends LinearLayout {
    private static final long MIN_LABEL_DWELL_MS = 1500L;

    private final DotsView dots;
    private final TextView label;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable drainPendingLabel = new Runnable() {
        @Override
        public void run() {
            if (pendingLabel != null) {
                setLabelNow(pendingLabel);
                pendingLabel = null;
            }
        }
    };

    private String pendingLabel;
    private long labelShownAt;

    LoadingIndicatorView(Context context, boolean messageStyle) {
        super(context);
        setOrientation(HORIZONTAL);
        setGravity(Gravity.CENTER_VERTICAL);
        setVisibility(View.GONE);

        int horizontalPadding = dp(messageStyle ? 14 : 10);
        int verticalPadding = dp(messageStyle ? 10 : 8);
        setPadding(horizontalPadding, verticalPadding, horizontalPadding, verticalPadding);

        if (!messageStyle) {
            GradientDrawable active = new GradientDrawable();
            active.setColor(0xFFFFFBF5);
            active.setCornerRadius(dp(12));
            active.setStroke(dp(2), 0xFFE68145);
            setBackground(active);
        }

        dots = new DotsView(context);
        dots.setVisibility(View.GONE);
        dots.setStyle(messageStyle ? 12 : 7, messageStyle ? 7 : 4,
                messageStyle ? 0xFF13866F : 0xFF697587);
        addView(dots, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        label = new TextView(context);
        label.setTextSize(messageStyle ? 17f : 14f);
        label.setTextColor(messageStyle ? 0xFF161B26 : 0xFF697587);
        LinearLayout.LayoutParams labelParams = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
        labelParams.leftMargin = dp(messageStyle ? 10 : 8);
        addView(label, labelParams);
    }

    void show(String text) {
        setVisibility(View.VISIBLE);
        dots.setVisibility(View.VISIBLE);
        pendingLabel = null;
        handler.removeCallbacks(drainPendingLabel);
        setLabelNow(text);
        dots.start();
    }

    void updateLabel(String text) {
        long remaining = MIN_LABEL_DWELL_MS - (SystemClock.uptimeMillis() - labelShownAt);
        if (remaining <= 0L) {
            setLabelNow(text);
            return;
        }
        pendingLabel = text;
        handler.removeCallbacks(drainPendingLabel);
        handler.postDelayed(drainPendingLabel, remaining);
    }

    void hide() {
        pendingLabel = null;
        handler.removeCallbacks(drainPendingLabel);
        dots.stop();
        dots.setVisibility(View.GONE);
        setVisibility(View.GONE);
    }

    private void setLabelNow(String text) {
        if (text == null || text.length() == 0) {
            return;
        }
        label.setText(text);
        labelShownAt = SystemClock.uptimeMillis();
    }

    private int dp(float value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
    }
}
