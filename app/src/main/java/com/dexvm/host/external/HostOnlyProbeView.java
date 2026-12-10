package com.dexvm.host.external;

import android.content.Context;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;

/**
 * View implementation that exists only in the host application dex.
 *
 * <p>Neither runtime-libs nor the guest target APK contains this class.
 */
public final class HostOnlyProbeView extends LinearLayout {
    private int mProbeCalls;
    private final Button mButton;

    public HostOnlyProbeView(Context context) {
        super(context);
        setOrientation(HORIZONTAL);
        setMinimumWidth(120);
        setMinimumHeight(48);
        setClickable(true);
        setFocusable(true);
        setContentDescription("HOST_ONLY_VIEW");
        mButton = new Button(context);
        mButton.setText("Host-only button");
        mButton.setContentDescription("HOST_ONLY_BUTTON");
        mButton.setOnClickListener(clicked -> {
            mProbeCalls++;
            mButton.setText("Clicked " + mProbeCalls);
            invalidate();
        });
        addView(mButton, new LinearLayout.LayoutParams(
                LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT));
    }

    public String probeHostViewMethod() {
        mProbeCalls++;
        return "guest-vm:" + getClass().getName()
                + ":view=" + View.class.isAssignableFrom(getClass())
                + ":calls=" + mProbeCalls;
    }

}
