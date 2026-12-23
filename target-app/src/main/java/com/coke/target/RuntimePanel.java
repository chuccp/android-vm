package com.coke.target;

import android.content.Context;
import android.util.Log;
import android.view.Gravity;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Custom ViewGroup built by target code, not by the VM renderer.
 */
public final class RuntimePanel extends LinearLayout {
    private final TextView label;
    private final TextView fileLabel;
    private final TextView socketLabel;
    private final TextView monitorLabel;
    private final TextView httpLabel;
    private final TextView nettyLabel;
    private final TextView asyncLabel;
    private final TextView cycleLabel;
    private int score;

    public RuntimePanel(Context context) {
        super(context);
        setOrientation(VERTICAL);
        setGravity(Gravity.CENTER);

        label = new TextView(context);
        label.setText("Programmatic VM panel");
        label.setGravity(Gravity.CENTER);
        addRow(label, 24);

        fileLabel = new TextView(context);
        fileLabel.setText("Guest file pending");
        addRow(fileLabel, 36);

        socketLabel = new TextView(context);
        socketLabel.setText("Guest socket pending");
        addRow(socketLabel, 24);

        monitorLabel = new TextView(context);
        monitorLabel.setText("Guest monitor pending");
        addRow(monitorLabel, 24);

        httpLabel = new TextView(context);
        httpLabel.setText("Guest HTTP pending");
        addRow(httpLabel, 24);

        nettyLabel = new TextView(context);
        nettyLabel.setText("Netty HTTP pending");
        addRow(nettyLabel, 24);

        asyncLabel = new TextView(context);
        asyncLabel.setText("Guest Handler pending");
        addRow(asyncLabel, 24);

        cycleLabel = new TextView(context);
        cycleLabel.setText("UI cycle 0: VISIBLE alpha=1.0 selected=false");
        addRow(cycleLabel, 24);
    }

    public void updateScore(int value) {
        score = value;
        label.setText("Programmatic VM panel: " + score);
    }

    public void updateTouchCount(int value) {
        label.setText("Touch count: " + value);
    }

    public void updateFileStatus(String value) {
        fileLabel.setText(value);
        Log.i("NestVmTargetStatus", value);
    }

    public void updateSocketStatus(String value) {
        socketLabel.setText(value);
        Log.i("NestVmTargetStatus", value);
    }

    public void updateMonitorStatus(String value) {
        monitorLabel.setText(value);
    }

    public void updateHttpStatus(String value) {
        httpLabel.setText(value);
        Log.i("NestVmTargetStatus", value);
    }

    public void updateNettyStatus(String value) {
        nettyLabel.setText(value);
    }

    public void updateAsyncStatus(String value) {
        asyncLabel.setText(value);
    }

    public void updateUiCycle(String value) {
        cycleLabel.setText(value);
    }

    private void addRow(TextView view, int heightDp) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
        view.setMinHeight(dp(heightDp));
        addView(view, params);
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
