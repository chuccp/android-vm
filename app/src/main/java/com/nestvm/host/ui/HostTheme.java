package com.nestvm.host.ui;

import android.content.Context;
import android.graphics.drawable.GradientDrawable;

final class HostTheme {
    static final int BG_TOP = 0xFFF9FCFF;
    static final int BG_BOTTOM = 0xFFE3ECF8;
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

    static GradientDrawable card(Context context, int color, float radiusDp,
                                 int strokeColor, float strokeDp) {
        GradientDrawable drawable = card(context, color, radiusDp);
        drawable.setStroke(Math.max(1, dp(context, strokeDp)), strokeColor);
        return drawable;
    }

    static GradientDrawable dashedCard(Context context, int fillColor, float radiusDp,
                                       int strokeColor, float strokeDp,
                                       float dashDp, float gapDp) {
        GradientDrawable drawable = card(context, fillColor, radiusDp);
        drawable.setStroke(Math.max(1, dp(context, strokeDp)), strokeColor,
                dp(context, dashDp), dp(context, gapDp));
        return drawable;
    }
}
