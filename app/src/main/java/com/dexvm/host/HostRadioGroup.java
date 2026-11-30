package com.dexvm.host;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;
import android.widget.RadioGroup;

/** RadioGroup that keeps guest view ids so mCheckedId can be synchronized. */
final class HostRadioGroup extends RadioGroup implements GuestChildContainer {
    private static final int NO_PENDING_CHECK = Integer.MIN_VALUE;
    private int pendingCheckedId = NO_PENDING_CHECK;

    HostRadioGroup(Context context) {
        super(context);
        setOrientation(VERTICAL);
    }

    @Override
    public void addGuestChild(View child) {
        if (child.getParent() instanceof ViewGroup) {
            ((ViewGroup) child.getParent()).removeView(child);
        }
        addView(child, new ViewGroup.MarginLayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        if (pendingCheckedId != NO_PENDING_CHECK) applyCheckedId(pendingCheckedId);
    }

    @Override
    public void removeGuestChild(View child) {
        removeView(child);
    }

    @Override
    public void clearGuestChildren() {
        removeAllViews();
    }

    void applyCheckedId(int checkedId) {
        pendingCheckedId = checkedId;
        if (checkedId == -1) {
            clearCheck();
            return;
        }
        View child = findViewById(checkedId);
        if (child != null) check(checkedId);
    }
}
