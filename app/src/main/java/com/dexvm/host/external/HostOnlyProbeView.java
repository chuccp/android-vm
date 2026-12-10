package com.dexvm.host.external;

import android.content.Context;
import android.graphics.Canvas;
import android.view.View;

/**
 * View implementation that exists only in the host application dex.
 *
 * <p>Neither runtime-libs nor the guest target APK contains this class.
 */
public final class HostOnlyProbeView extends View {
    private int mProbeCalls;

    public HostOnlyProbeView(Context context) {
        super(context);
        setMinimumWidth(120);
        setMinimumHeight(48);
    }

    public String probeHostViewMethod() {
        mProbeCalls++;
        return "host-art:" + getClass().getName()
                + ":view=" + View.class.isAssignableFrom(getClass())
                + ":calls=" + mProbeCalls;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
    }
}
