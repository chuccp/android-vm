package com.dexvm.host.ui;

import android.content.Context;
import android.graphics.drawable.GradientDrawable;

final class HostTheme {
    static final int BG_BOTTOM = 0xFFDDE7F4;
    static final int CARD = 0xFFFFFFFF;
    static final int CARD_SOFT = 0xF2FFFFFF;
    static final int TEXT = 0xFF161B26;
    static final int TEXT_SECONDARY = 0xFF697587;
    static final int ACCENT = 0xFF315CAB;
    static final int DIAG_BG = 0xFF071C24;
    static final int DIAG_TEXT = 0xFFB7D8D0;

    private HostTheme() {}

    static int dp(Context context, float value) {
        return Math.round(value * context.getResources().getDisplayMetrics().density);
    }

    static GradientDrawable card(Context context, int color, float radiusDp) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(color);
        drawable.setCornerRadius(dp(context, radiusDp));
        return drawable;
    }
}
