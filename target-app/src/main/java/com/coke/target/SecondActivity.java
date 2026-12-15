package com.coke.target;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Second Activity used to exercise the guest Activity launch path:
 * MainActivity -> startActivity(SecondActivity) -> fresh content scene.
 */
public final class SecondActivity extends Activity {

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(48, 96, 48, 48);
        root.setBackgroundColor(0xFFEFF7F3);

        TextView title = new TextView(this);
        title.setText(R.string.second_activity_title);
        title.setTextSize(24f);
        title.setTextColor(0xFF147D6A);
        title.setGravity(Gravity.CENTER_HORIZONTAL);
        root.addView(title, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));

        TextView detail = new TextView(this);
        detail.setText(R.string.second_activity_detail);
        detail.setTextSize(16f);
        detail.setTextColor(0xFF243B3A);
        LinearLayout.LayoutParams detailParams = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        detailParams.topMargin = 32;
        root.addView(detail, detailParams);
        setContentView(root);
    }
}
