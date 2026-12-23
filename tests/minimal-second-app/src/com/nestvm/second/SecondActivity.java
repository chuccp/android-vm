package com.nestvm.second;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.view.TextureView;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Minimal second guest app used by tools/scene_multiapp_tests.ps1. It provides
 * a text node, a host-widget button and a TextureView plugin surface so the
 * harness can exercise app switching, Scene clearing and plugin input.
 */
public final class SecondActivity extends Activity {
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(48, 96, 48, 48);
        root.setBackgroundColor(0xFFEAF4FF);

        final TextView status = new TextView(this);
        status.setText("SECOND APP READY");
        status.setTextSize(28f);
        status.setTextColor(0xFF102A43);
        status.setGravity(Gravity.CENTER_HORIZONTAL);
        root.addView(status, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));

        TextureView surface = new TextureView(this);
        surface.setContentDescription("SECOND SURFACE");
        LinearLayout.LayoutParams surfaceParams = new LinearLayout.LayoutParams(
                420, 360);
        surfaceParams.topMargin = 48;
        root.addView(surface, surfaceParams);

        Button action = new Button(this);
        action.setText("SECOND ACTION");
        action.setTextSize(18f);
        action.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                status.setText("SECOND CLICKED");
            }
        });
        LinearLayout.LayoutParams actionParams = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 160);
        actionParams.topMargin = 64;
        root.addView(action, actionParams);
        setContentView(root);
    }
}
